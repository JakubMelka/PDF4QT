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

// Rendering of page contents: the text state of the processor, the fonts and the profiles of the
// caches, numbers and tokens, which cannot be read, and the colors of the pages of reported issues
// (contenttestdocuments.h, "Documents of reported pages"). That these pages keep their look, when
// Edit Content changes them, is checked by the same documents in tst_contentroundtriptest.cpp.

#include "contenttestdocuments.h"

#include "pdfblpainter.h"
#include "pdfcms.h"
#include "pdfcolorspaces.h"
#include "pdfconstants.h"
#include "pdfdocumentbuilder.h"
#include "pdfexecutionpolicy.h"
#include "pdffont.h"
#include "pdfoptionalcontent.h"
#include "pdfpagecontentprocessor.h"
#include "pdfpainter.h"
#include "pdfrenderer.h"
#include "pdftransparencyrenderer.h"
#include "pdfutils.h"

#include <QtTest>
#include <QColor>
#include <QColorSpace>
#include <QCryptographicHash>
#include <QImage>
#include <QPainter>
#include <QPaintEngine>

#include <array>
#include <atomic>
#include <barrier>
#include <cmath>
#include <functional>
#include <memory>
#include <set>
#include <thread>
#include <vector>

using Documents = pdftest::ContentTestDocuments;

/// Records the text matrices at the beginning of each text object and the
/// graphic state updates, which report a change of the text matrices after
/// the end of the first text object, outside of the text objects.
class TextMatrixRecordingProcessor : public pdf::PDFPageContentProcessor
{
public:
    using pdf::PDFPageContentProcessor::PDFPageContentProcessor;

    std::vector<QTransform> textMatricesAtTextBegin;
    std::vector<QTransform> textLineMatricesAtTextBegin;
    int textMatrixUpdatesOutsideTextObject = 0;

protected:
    virtual void performInterceptInstruction(Operator currentOperator, ProcessOrder processOrder, const QByteArray& operatorAsText) override
    {
        pdf::PDFPageContentProcessor::performInterceptInstruction(currentOperator, processOrder, operatorAsText);

        if (currentOperator == Operator::TextBegin && processOrder == ProcessOrder::BeforeOperation)
        {
            textMatricesAtTextBegin.push_back(getGraphicState()->getTextMatrix());
            textLineMatricesAtTextBegin.push_back(getGraphicState()->getTextLineMatrix());
        }

        if (currentOperator == Operator::TextEnd && processOrder == ProcessOrder::AfterOperation)
        {
            m_isTextObjectEnded = true;
        }
    }

    virtual void performUpdateGraphicsState(const pdf::PDFPageContentProcessorState& state) override
    {
        pdf::PDFPageContentProcessor::performUpdateGraphicsState(state);

        // The first update of the page reports the whole initial state as changed
        const pdf::PDFPageContentProcessorState::StateFlags flags = state.getStateFlags();
        const bool isTextMatrixChanged = flags.testFlag(pdf::PDFPageContentProcessorState::StateTextMatrix) ||
                                         flags.testFlag(pdf::PDFPageContentProcessorState::StateTextLineMatrix);
        if (m_isTextObjectEnded && !isTextProcessing() && isTextMatrixChanged)
        {
            ++textMatrixUpdatesOutsideTextObject;
        }
    }

private:
    bool m_isTextObjectEnded = false;
};

class ContentRenderingTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void blendTargetStorage();
    void parallelImageErrors();
    void cmykImageWithoutProfile();
    void cmykProfileCache();
    void placedImage_data();
    void placedImage();
    void imageOpacity_data();
    void imageOpacity();
    void textMatrixIsDiscardedAtTextEnd();
    void sharedFontIdentityTransform();
    void fontsRemovedFromCacheAreReleased_data();
    void fontsRemovedFromCacheAreReleased();
    void minusSignInTheMiddleOfNumberIsIgnored();
    void invalidTokenKeepsPreviousOperands();
    void invalidTokenInvalidatesOperator();
    void textColors();
    void formShading();
    void shadingSpace_data();
    void shadingSpace();
    void transparencyGroups_data();
    void transparencyGroups();
    void transparencyGroupColorSpace_data();
    void transparencyGroupColorSpace();
    void colorSpacesOfTheSameNameAreNotMixed();
    void iccProfileIsSharedByColorSpaces();
    void iccProfileOfAnotherDocumentVersion();
    void curvedClip();

private:
    /// Renders the first page (200 x 200 points) into an image of 400 x 400 pixels
    static QImage renderPage(const pdf::PDFDocument* document, QList<pdf::PDFRenderError>* errors = nullptr);

    /// The same by the transparency renderer, which composes transparency groups before they are
    /// blended with the backdrop (the renderer used by renderPage only approximates it)
    static QImage renderPageWithTransparency(const pdf::PDFDocument* document);

    /// The same by the precompiled page of the page view, drawn by the raster engine of Qt or by Blend2D
    static QImage renderCompiledPage(const pdf::PDFDocument* document, bool isBlend2D);

    /// The color of the page point in the image of renderPage
    static QColor getPageColor(const QImage& image, QPointF point);

    static bool isColor(const QColor& color, const QColor& expected, int tolerance);

    /// A page with the content and the font /F1 (Helvetica)
    static pdf::PDFDocument createDocumentWithText(QByteArray pageContent) { return Documents::createDocument(std::move(pageContent), &Documents::createHelveticaResources); }
};

QImage ContentRenderingTest::renderPage(const pdf::PDFDocument* document, QList<pdf::PDFRenderError>* errors)
{
    pdf::PDFCMSGeneric cms;
    pdf::PDFFontCache fontCache(32, 32);
    pdf::PDFICCProfileCache iccProfileCache;
    pdf::PDFOptionalContentActivity activity(document, pdf::OCUsage::View, nullptr);
    fontCache.setDocument(pdf::PDFModifiedDocument(const_cast<pdf::PDFDocument*>(document), &activity));
    iccProfileCache.setDocument(pdf::PDFModifiedDocument(const_cast<pdf::PDFDocument*>(document), &activity));

    pdf::PDFRenderer renderer(document, &fontCache, &iccProfileCache, &cms, &activity,
                              pdf::PDFRenderer::Features(), pdf::PDFMeshQualitySettings());

    QImage image(400, 400, QImage::Format_RGB888);
    image.fill(Qt::white);

    QPainter painter(&image);
    const QList<pdf::PDFRenderError> renderErrors = renderer.render(&painter, QRectF(0, 0, image.width(), image.height()), 0);
    painter.end();
    if (errors)
    {
        *errors = renderErrors;
    }
    return image;
}

QImage ContentRenderingTest::renderPageWithTransparency(const pdf::PDFDocument* document)
{
    const pdf::PDFPage* page = document->getCatalog()->getPage(0);

    pdf::PDFCMSGeneric cms;
    pdf::PDFFontCache fontCache(32, 32);
    pdf::PDFICCProfileCache iccProfileCache;
    pdf::PDFOptionalContentActivity activity(document, pdf::OCUsage::View, nullptr);
    fontCache.setDocument(pdf::PDFModifiedDocument(const_cast<pdf::PDFDocument*>(document), &activity));
    iccProfileCache.setDocument(pdf::PDFModifiedDocument(const_cast<pdf::PDFDocument*>(document), &activity));

    const QSize imageSize(400, 400);
    pdf::PDFInkMapper inkMapper(nullptr, document);
    pdf::PDFTransparencyRendererSettings settings;
    QTransform pagePointToDevicePointMatrix = pdf::PDFRenderer::createPagePointToDevicePointMatrix(page, QRect(QPoint(0, 0), imageSize));
    pdf::PDFTransparencyRenderer renderer(page, document, &fontCache, &iccProfileCache, &cms, &activity, &inkMapper, settings, pagePointToDevicePointMatrix);

    renderer.beginPaint(imageSize);
    renderer.processContents();
    renderer.endPaint();

    return renderer.toImage(false, true, pdf::PDFRGB{ 1.0f, 1.0f, 1.0f }).convertToFormat(QImage::Format_RGB888);
}

QImage ContentRenderingTest::renderCompiledPage(const pdf::PDFDocument* document, bool isBlend2D)
{
    const pdf::PDFPage* page = document->getCatalog()->getPage(0);

    pdf::PDFCMSGeneric cms;
    pdf::PDFFontCache fontCache(32, 32);
    pdf::PDFICCProfileCache iccProfileCache;
    pdf::PDFOptionalContentActivity activity(document, pdf::OCUsage::View, nullptr);
    fontCache.setDocument(pdf::PDFModifiedDocument(const_cast<pdf::PDFDocument*>(document), &activity));
    iccProfileCache.setDocument(pdf::PDFModifiedDocument(const_cast<pdf::PDFDocument*>(document), &activity));

    const pdf::PDFRenderer renderer(document, &fontCache, &iccProfileCache, &cms, &activity,
                                    pdf::PDFRenderer::Features(), pdf::PDFMeshQualitySettings());
    pdf::PDFPrecompiledPage compiledPage;
    renderer.compile(&compiledPage, 0);

    QImage image(400, 400, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::white);

    const QTransform matrix = pdf::PDFRenderer::createPagePointToDevicePointMatrix(page, QRect(QPoint(0, 0), image.size()));
    if (isBlend2D)
    {
        // The device starts with an empty (transparent) image
        pdf::PDFBLPaintDevice device(image, false);
        QPainter painter(&device);
        painter.fillRect(QRect(QPoint(0, 0), image.size()), Qt::white);
        compiledPage.draw(&painter, page->getCropBox(), matrix, pdf::PDFRenderer::Features(), 1.0);
    }
    else
    {
        QPainter painter(&image);
        compiledPage.draw(&painter, page->getCropBox(), matrix, pdf::PDFRenderer::Features(), 1.0);
    }
    return image;
}

QColor ContentRenderingTest::getPageColor(const QImage& image, QPointF point)
{
    // The page 200 x 200 is rendered into the image 400 x 400 and
    // the vertical axis of the page coordinate space points up.
    return QColor(image.pixel(int(2.0 * point.x()), int(image.height() - 2.0 * point.y())));
}

bool ContentRenderingTest::isColor(const QColor& color, const QColor& expected, int tolerance)
{
    return qAbs(color.red() - expected.red()) <= tolerance && qAbs(color.green() - expected.green()) <= tolerance && qAbs(color.blue() - expected.blue()) <= tolerance;
}

void ContentRenderingTest::blendTargetStorage()
{
    QImage target;
    pdf::PDFBLPaintDevice device(target, false);
    QVERIFY(!device.paintEngine()->begin(&device));
    target = QImage(8, 8, QImage::Format_Grayscale8);
    QVERIFY(!device.paintEngine()->begin(&device));

    target = QImage(8, 8, QImage::Format_ARGB32_Premultiplied);
    target.fill(Qt::red);
    const QImage previous = target;
    QPainter painter;
    QVERIFY(painter.begin(&device));
    painter.fillRect(target.rect(), Qt::blue);
    QVERIFY(painter.end());
    QCOMPARE(previous.pixelColor(0, 0), QColor(Qt::red));
    QCOMPARE(target.pixelColor(0, 0), QColor(Qt::blue));
}

void ContentRenderingTest::parallelImageErrors()
{
    // The page processor is not thread safe. Even a system with installed CMYK
    // profiles must exercise the missing-profile path, with many independent rows.
    class Reporter final : public pdf::PDFRenderErrorReporter
    {
    public:
        void reportRenderError(pdf::RenderErrorType, QString) override { ++unexpected; }
        void reportRenderErrorOnce(pdf::RenderErrorType type, QString message) override
        {
            ++calls;
            if (std::this_thread::get_id() != owner || type != pdf::RenderErrorType::Error || message.isEmpty())
            {
                ++unexpected;
            }
        }

        const std::thread::id owner = std::this_thread::get_id();
        std::atomic<int> calls = 0;
        std::atomic<int> unexpected = 0;
    };

    pdf::PDFCMSManager manager(nullptr);
    pdf::PDFCMSSettings settings = manager.getDefaultSettings();
    settings.deviceCMYK = QStringLiteral("missing-test-profile");
    settings.isConsiderOutputIntent = false;
    manager.setSettings(settings);
    const pdf::PDFCMSPointer cms = manager.getCurrentCMS();
    const auto colorSpace = pdf::PDFAbstractColorSpace::createDeviceColorSpaceByName(nullptr, nullptr, nullptr, "DeviceCMYK");

    using Strategy = pdf::PDFExecutionPolicy::Strategy;
    using Mask = pdf::PDFImageData::MaskingType;
    const auto restore = qScopeGuard([]() { pdf::PDFExecutionPolicy::setStrategy(Strategy::PageMultithreaded); });
    pdf::PDFExecutionPolicy::setStrategy(Strategy::AlwaysMultithreaded);

    constexpr int HEIGHT = 257;
    const QByteArray row = QByteArray::fromHex("ff000000 00ff0000 0000ff00");
    const pdf::PDFImageData alpha(1, 8, 3, HEIGHT, 3, Mask::None, QByteArray(3 * HEIGHT, char(255)), {}, {}, {});
    for (Mask mask : { Mask::None, Mask::SoftMask, Mask::ColorKeyMasking })
    {
        Reporter reporter;
        const pdf::PDFImageData data(4, 8, 3, HEIGHT, 12, mask, row.repeated(HEIGHT), { 0, 0, 0, 0, 0, 0, 0, 0 }, {}, {});
        const QImage image = colorSpace->getImage(data, alpha, cms.data(), pdf::RenderingIntent::Perceptual, &reporter, nullptr);
        QCOMPARE(reporter.unexpected.load(), 0);
        QCOMPARE(reporter.calls.load(), 1);
        QCOMPARE(image.size(), QSize(3, HEIGHT));
        for (int y = 0; y < HEIGHT; ++y)
        {
            QCOMPARE(image.pixel(0, y), qRgb(0, 255, 255));
            QCOMPARE(image.pixel(1, y), qRgb(255, 0, 255));
            QCOMPARE(image.pixel(2, y), qRgb(255, 255, 0));
        }
    }
}

void ContentRenderingTest::cmykImageWithoutProfile()
{
    pdf::PDFCMSManager manager(nullptr);
    pdf::PDFCMSSettings settings = manager.getDefaultSettings();
    settings.deviceCMYK = QStringLiteral("missing-test-profile");
    settings.isConsiderOutputIntent = false;
    manager.setSettings(settings);
    const pdf::PDFCMSPointer cms = manager.getCurrentCMS();
    const auto colorSpace = pdf::PDFAbstractColorSpace::createDeviceColorSpaceByName(nullptr, nullptr, nullptr, "DeviceCMYK");
    pdf::PDFRenderErrorReporterDummy reporter;

    // All pairs of an ink and the black channel, with padding after each row.
    constexpr int WIDTH = 256;
    constexpr int STRIDE = 4 * WIDTH + 1;
    QByteArray samples(STRIDE * 256, char(0x7f));
    for (int k = 0; k < 256; ++k)
    {
        for (int c = 0; c < WIDTH; ++c)
        {
            char* pixel = samples.data() + k * STRIDE + c * 4;
            pixel[0] = pixel[1] = pixel[2] = char(c);
            pixel[3] = char(k);
        }
    }

    const pdf::PDFImageData data(4, 8, WIDTH, 256, STRIDE, pdf::PDFImageData::MaskingType::None, samples, {}, {}, {});
    const QImage image = colorSpace->getImage(data, pdf::PDFImageData(), cms.data(), pdf::RenderingIntent::Perceptual, &reporter, nullptr);
    QCOMPARE(image.size(), QSize(WIDTH, 256));
    for (int k = 0; k < 256; ++k)
    {
        for (int c = 0; c < WIDTH; ++c)
        {
            // The old per-pixel fallback is Qt's CMYK conversion.
            const float ink = float(c / 255.0);
            QCOMPARE(image.pixel(c, k), QColor::fromCmykF(ink, ink, ink, float(k / 255.0)).rgb());
        }
    }

    // A Decode array can invert ink levels even for a byte-aligned row.
    const pdf::PDFImageData inverted(4, 8, 1, 1, 4, pdf::PDFImageData::MaskingType::None,
                                     QByteArray(4, char(0)), {}, { 1, 0, 0, 1, 0, 1, 0, 1 }, {});
    const QImage decoded = colorSpace->getImage(inverted, pdf::PDFImageData(), cms.data(), pdf::RenderingIntent::Perceptual, &reporter, nullptr);
    QCOMPARE(decoded.pixel(0, 0), qRgb(0, 255, 255));

    // On 16-bit samples Qt's intermediate rounding can affect the final byte.
    const pdf::PDFImageData precise(4, 16, 1, 1, 8, pdf::PDFImageData::MaskingType::None,
                                    QByteArray::fromHex("06e0 06e0 06e0 63b5"), {}, {}, {});
    const QImage highDepth = colorSpace->getImage(precise, pdf::PDFImageData(), cms.data(), pdf::RenderingIntent::Perceptual, &reporter, nullptr);
    const float ink = float(1760 / 65535.0);
    QCOMPARE(highDepth.pixel(0, 0), QColor::fromCmykF(ink, ink, ink, float(25525 / 65535.0)).rgb());
}

void ContentRenderingTest::cmykProfileCache()
{
    // Model two different transforms without requiring an installed ICC profile.
    class Profile final : public pdf::PDFCMSGeneric
    {
    public:
        QString getDeviceProfileName(ColorSpaceType) const override { return name; }

        bool fillRGBBufferFromDeviceCMYK(const std::vector<float>& colors, pdf::RenderingIntent intent,
                                         unsigned char* output, pdf::PDFRenderErrorReporter* reporter) const override
        {
            converted += colors.size() / 4;
            if (!PDFCMSGeneric::fillRGBBufferFromDeviceCMYK(colors, intent, output, reporter))
            {
                return false;
            }
            if (intent == pdf::RenderingIntent::Saturation)
            {
                for (size_t i = 0; i < colors.size() / 4 * 3; ++i)
                {
                    output[i] = 255 - output[i];
                }
            }
            return true;
        }

        QString name = QStringLiteral("CMYK");
        mutable std::atomic<size_t> converted = 0;
    };

    // A partial last batch and unaligned rows. The first two samples collide
    // in the table on little-endian systems. Include both white and black.
    constexpr int WIDTH = 513;
    constexpr int HEIGHT = 513;
    const QByteArray pattern = QByteArray::fromHex("00000000 13ba0200 12345678 ffffffff 00ff0000 0020c09a 00ff0000 00ff0000");
    const QByteArray row = pattern.repeated(64) + QByteArray::fromHex("0000ff00 7f");
    const pdf::PDFImageData data(4, 8, WIDTH, HEIGHT, WIDTH * 4 + 1, pdf::PDFImageData::MaskingType::None,
                                 row.repeated(HEIGHT), {}, {}, {});
    const auto space = pdf::PDFAbstractColorSpace::createDeviceColorSpaceByName(nullptr, nullptr, nullptr, "DeviceCMYK");
    const pdf::PDFCMSGeneric reference;
    pdf::PDFRenderErrorReporterDummy reporter;
    QImage expected = space->getImage(data, pdf::PDFImageData(), &reference, pdf::RenderingIntent::Perceptual, &reporter, nullptr);
    QCOMPARE(expected.size(), QSize(WIDTH, HEIGHT));

    using Strategy = pdf::PDFExecutionPolicy::Strategy;
    const auto restore = qScopeGuard([]() { pdf::PDFExecutionPolicy::setStrategy(Strategy::PageMultithreaded); });
    pdf::PDFExecutionPolicy::setStrategy(Strategy::AlwaysMultithreaded);
    Profile profile;
    for (const auto intent : { pdf::RenderingIntent::Perceptual, pdf::RenderingIntent::Saturation })
    {
        profile.converted = 0;
        const QImage actual = space->getImage(data, pdf::PDFImageData(), &profile, intent, &reporter, nullptr);
        QCOMPARE(actual, expected);
        QVERIFY(profile.converted > 0);
        QVERIFY(profile.converted < WIDTH * HEIGHT);
        expected.invertPixels();
    }

    // A custom CMS may have no profile name and still implement a transform.
    profile.name.clear();
    profile.converted = 0;
    expected.invertPixels();
    const QImage unnamed = space->getImage(data, pdf::PDFImageData(), &profile, pdf::RenderingIntent::Saturation, &reporter, nullptr);
    QCOMPARE(unnamed, expected);
    QCOMPARE(profile.converted.load(), size_t(WIDTH * HEIGHT));
}

void ContentRenderingTest::placedImage_data()
{
    using Variant = Documents::PlacedImageVariant;

    QTest::addColumn<Variant>("variant");
    QTest::addColumn<QPointF>("upperPoint");
    QTest::addColumn<QColor>("upperColor");
    QTest::addColumn<QPointF>("lowerPoint");
    QTest::addColumn<QColor>("lowerColor");

    const QPointF upper(50, 60);
    const QPointF lower(50, 40);
    QTest::newRow("soft mask") << Variant::SoftMask << upper << QColor(Qt::red) << lower << QColor(Qt::white);
    QTest::newRow("stencil mask") << Variant::StencilMask << upper << QColor(Qt::black) << lower << QColor(Qt::white);
    QTest::newRow("form") << Variant::Form << upper << QColor(Qt::red) << lower << QColor(Qt::blue);

    // Issue #238 - an image painted by a tiling pattern
    QTest::newRow("tiling pattern") << Variant::TilingPattern << upper << QColor(Qt::red) << lower << QColor(Qt::blue);
    QTest::newRow("rotated twice") << Variant::RotatedTwice << QPointF(40, 50) << QColor(Qt::red) << QPointF(60, 50) << QColor(Qt::blue);

    // ISO 32000-2, 11.3.6: 0.2 x (the white paper multiplied by the color) + 0.8 x the white paper
    QTest::newRow("transparent state") << Variant::TransparentState << upper << QColor(255, 204, 204) << lower << QColor(204, 204, 255);
}

void ContentRenderingTest::placedImage()
{
    QFETCH(Documents::PlacedImageVariant, variant);
    QFETCH(QPointF, upperPoint);
    QFETCH(QColor, upperColor);
    QFETCH(QPointF, lowerPoint);
    QFETCH(QColor, lowerColor);

    const pdf::PDFDocument document = Documents::createPlacedImageDocument(variant);
    QList<pdf::PDFRenderError> errors;
    const QImage image = renderPage(&document, &errors);
    QVERIFY2(errors.isEmpty(), qPrintable(errors.isEmpty() ? QString() : errors.front().message));

    const QColor upper = getPageColor(image, upperPoint);
    const QColor lower = getPageColor(image, lowerPoint);
    QVERIFY2(isColor(upper, upperColor, 2), qPrintable(upper.name()));
    QVERIFY2(isColor(lower, lowerColor, 2), qPrintable(lower.name()));
    QCOMPARE(getPageColor(image, QPointF(150, 150)), QColor(Qt::white));
}

void ContentRenderingTest::imageOpacity_data()
{
    QTest::addColumn<QByteArray>("content");
    QTest::addColumn<QColor>("expected");

    // ISO 32000-2, 11.3.7.2: the opacity is the product of the mask of the image, of the constant alpha ca and
    // of the opacity of the group; the result over the white paper is opacity x color + (1 - opacity) x white.
    // The soft mask has the value 102 / 255 = 0.4.
    const QByteArray place = "100 0 0 100 50 50 cm ";
    QTest::newRow("opaque") << QByteArray("q " + place + "/Red Do Q") << QColor(255, 0, 0);
    QTest::newRow("image") << QByteArray("q /A20 gs " + place + "/Red Do Q") << QColor(255, 204, 204);
    QTest::newRow("bitonal image") << QByteArray("q /A20 gs " + place + "/Bitonal Do Q") << QColor(204, 204, 204);
    QTest::newRow("indexed image") << QByteArray("q /A20 gs " + place + "BI /W 1 /H 1 /BPC 8 /CS [/Indexed /DeviceRGB 1 <0000FFFF0000>] /F /AHx ID 01> EI Q") << QColor(255, 204, 204);
    QTest::newRow("image of 16 bits") << QByteArray("q /A20 gs " + place + "BI /W 1 /H 1 /BPC 16 /CS /G /F /AHx ID 0000> EI Q") << QColor(204, 204, 204);
    QTest::newRow("stencil mask") << QByteArray("q 0 0 1 rg /A20 gs " + place + "/Stencil Do Q") << QColor(204, 204, 255);
    QTest::newRow("inline image") << QByteArray("q /A20 gs " + place + "BI /W 1 /H 1 /BPC 8 /CS /G /F /AHx ID 00> EI Q") << QColor(204, 204, 204);
    QTest::newRow("soft mask") << QByteArray("q " + place + "/Masked Do Q") << QColor(255, 153, 153);
    QTest::newRow("soft mask and alpha") << QByteArray("q /A50 gs " + place + "/Masked Do Q") << QColor(255, 204, 204);
    QTest::newRow("fully transparent") << QByteArray("q /A0 gs " + place + "/Red Do Q") << QColor(255, 255, 255);
    QTest::newRow("alpha of a finished state") << QByteArray("q /A20 gs Q q " + place + "/Red Do Q") << QColor(255, 0, 0);
    QTest::newRow("only the stroking alpha") << QByteArray("q /S20 gs " + place + "/Red Do Q") << QColor(255, 0, 0);
    QTest::newRow("form") << QByteArray("q /A20 gs " + place + "/Form Do Q") << QColor(255, 204, 204);
    QTest::newRow("group") << QByteArray("q /A50 gs " + place + "/Group Do Q") << QColor(255, 128, 128);
    QTest::newRow("alpha in a group") << QByteArray("q /A50 gs " + place + "/GroupOfTransparent Do Q") << QColor(255, 230, 230);
    QTest::newRow("soft mask in a group") << QByteArray("q /A50 gs " + place + "/GroupOfMasked Do Q") << QColor(255, 204, 204);
}

void ContentRenderingTest::imageOpacity()
{
    QFETCH(QByteArray, content);
    QFETCH(QColor, expected);

    const pdf::PDFDocument document = Documents::createDocument(content, [](pdf::PDFDocumentBuilder* builder)
    {
        using Entries = Documents::DictionaryEntries;
        const auto createImage = [builder](int size, int bitsPerComponent, const char* colorSpace, QByteArray data, Entries additionalEntries)
        {
            Entries entries = { { "Type", pdf::PDFObject::createName("XObject") },
                                { "Subtype", pdf::PDFObject::createName("Image") },
                                { "Width", pdf::PDFObject::createInteger(size) },
                                { "Height", pdf::PDFObject::createInteger(size) },
                                { "BitsPerComponent", pdf::PDFObject::createInteger(bitsPerComponent) } };
            if (colorSpace)
            {
                entries.emplace_back("ColorSpace", pdf::PDFObject::createName(colorSpace));
            }
            for (auto& entry : additionalEntries)
            {
                entries.emplace_back(std::move(entry));
            }
            return Documents::addStreamObject(builder, std::move(entries), std::move(data));
        };
        const auto createState = [](const char* key, double alpha)
        {
            return Documents::createDictionaryObject({ { key, pdf::PDFObject::createReal(alpha) } });
        };

        const QByteArray red = QByteArray::fromHex("FF0000").repeated(16);
        const pdf::PDFObject redImage = createImage(4, 8, "DeviceRGB", red, { });
        const pdf::PDFObject softMask = createImage(4, 8, "DeviceGray", QByteArray(16, char(102)), { });
        const pdf::PDFObject maskedImage = createImage(4, 8, "DeviceRGB", red, { { "SMask", softMask } });
        const pdf::PDFObject bitonalImage = createImage(8, 1, "DeviceGray", QByteArray(8, char(0)), { });
        const pdf::PDFObject stencil = createImage(8, 1, nullptr, QByteArray(8, char(0)), { { "ImageMask", pdf::PDFObject::createBool(true) } });

        const auto createForm = [&](QByteArray formContent, bool isGroup)
        {
            Entries entries = { { "Type", pdf::PDFObject::createName("XObject") },
                                { "Subtype", pdf::PDFObject::createName("Form") },
                                { "BBox", Documents::createIntegerArrayObject({ 0, 0, 1, 1 }) },
                                { "Resources", Documents::createDictionaryObject({ { "XObject", Documents::createDictionaryObject({ { "Red", redImage }, { "Masked", maskedImage } }) },
                                                                                   { "ExtGState", Documents::createDictionaryObject({ { "A20", createState("ca", 0.2) } }) } }) } };
            if (isGroup)
            {
                entries.emplace_back("Group", Documents::createDictionaryObject({ { "S", pdf::PDFObject::createName("Transparency") } }));
            }
            return Documents::addStreamObject(builder, std::move(entries), std::move(formContent));
        };

        pdf::PDFDictionaryBuilder resources;
        resources.addEntry(pdf::PDFInplaceOrMemoryString("ExtGState"), Documents::createDictionaryObject({ { "A0", createState("ca", 0.0) },
                                                                                                           { "A20", createState("ca", 0.2) },
                                                                                                           { "A50", createState("ca", 0.5) },
                                                                                                           { "S20", createState("CA", 0.2) } }));
        resources.addEntry(pdf::PDFInplaceOrMemoryString("XObject"), Documents::createDictionaryObject({ { "Red", redImage },
                                                                                                         { "Masked", maskedImage },
                                                                                                         { "Bitonal", bitonalImage },
                                                                                                         { "Stencil", stencil },
                                                                                                         { "Form", createForm("/Red Do", false) },
                                                                                                         { "Group", createForm("/Red Do", true) },
                                                                                                         { "GroupOfTransparent", createForm("/A20 gs /Red Do", true) },
                                                                                                         { "GroupOfMasked", createForm("/Masked Do", true) } }));
        return resources;
    });

    QList<pdf::PDFRenderError> errors;
    const std::array<std::pair<const char*, QImage>, 4> images = { std::make_pair("painter", renderPage(&document, &errors)),
                                                                   std::make_pair("precompiled page, Qt", renderCompiledPage(&document, false)),
                                                                   std::make_pair("precompiled page, Blend2D", renderCompiledPage(&document, true)),
                                                                   std::make_pair("transparency renderer", renderPageWithTransparency(&document)) };
    QVERIFY2(errors.isEmpty(), qPrintable(errors.isEmpty() ? QString() : errors.front().message));
    for (const auto& [name, image] : images)
    {
        const QColor color = getPageColor(image, QPointF(100, 100));
        QVERIFY2(isColor(color, expected, 2), qPrintable(QStringLiteral("%1: %2").arg(QLatin1String(name), color.name())));
        QCOMPARE(getPageColor(image, QPointF(20, 20)), QColor(Qt::white));
    }
}

void ContentRenderingTest::textMatrixIsDiscardedAtTextEnd()
{
    // The text matrix and the text line matrix exist only inside the text object.
    // The matrices of the previous text object must not be visible in the graphic
    // state at the beginning of the next one, and discarding them at the end of the
    // text object must not be reported as a change of the graphic state.
    QByteArray pageContent = "BT /F1 12 Tf 1 0 0 1 20 30 Tm (A) Tj 0 20 Td (B) Tj ET "
                             "1 0 0 1 5 5 cm 0 0 1 rg "
                             "BT (C) Tj ET";

    pdf::PDFDocument document = createDocumentWithText(pageContent);
    const pdf::PDFPage* page = document.getCatalog()->getPage(0);

    pdf::PDFCMSGeneric cms;
    pdf::PDFFontCache fontCache(32, 32);
    pdf::PDFICCProfileCache iccProfileCache;
    pdf::PDFOptionalContentActivity activity(&document, pdf::OCUsage::View, nullptr);
    fontCache.setDocument(pdf::PDFModifiedDocument(&document, &activity));
    iccProfileCache.setDocument(pdf::PDFModifiedDocument(&document, &activity));

    TextMatrixRecordingProcessor processor(page, &document, &fontCache, &iccProfileCache, &cms, &activity,
                                           QTransform(), pdf::PDFMeshQualitySettings());
    QList<pdf::PDFRenderError> errors = processor.processContents();
    QVERIFY(errors.isEmpty());

    QCOMPARE(processor.textMatricesAtTextBegin.size(), size_t(2));
    QCOMPARE(processor.textLineMatricesAtTextBegin.size(), size_t(2));

    for (size_t i = 0; i < processor.textMatricesAtTextBegin.size(); ++i)
    {
        QVERIFY(processor.textMatricesAtTextBegin[i].isIdentity());
        QVERIFY(processor.textLineMatricesAtTextBegin[i].isIdentity());
    }

    QCOMPARE(processor.textMatrixUpdatesOutsideTextObject, 0);
}

void ContentRenderingTest::sharedFontIdentityTransform()
{
    // Both text matrices are identity. Glyph is shared by the threads, but each painted
    // or clipped path must be a path of the thread, which shares no data with the glyph -
    // painting writes into the data of a path (also on Qt versions before 6.10, where an
    // identity transformation of a path returns a path sharing the data with the original).
    class GlyphProcessor : public pdf::PDFPageContentProcessor
    {
    public:
        using PDFPageContentProcessor::PDFPageContentProcessor;
        QImage image{64, 64, QImage::Format_ARGB32_Premultiplied};
        int paintedGlyphs = 0;
        int clippedPaths = 0;

    protected:
        void performPathPainting(const QPainterPath& path, bool, bool, bool text, Qt::FillRule) override
        {
            QPainter painter(&image);
            painter.translate(10, 10);
            painter.fillPath(path, Qt::black);
            if (text)
            {
                ++paintedGlyphs;
            }
        }

        void performClipping(const QPainterPath& path, Qt::FillRule) override
        {
            QPainter painter(&image);
            painter.translate(10, 10);
            painter.setClipPath(path);
            ++clippedPaths;
        }
    };

    pdf::PDFDocument document = createDocumentWithText("BT /F1 24 Tf 4 Tr (A) Tj ET");
    const pdf::PDFPage* page = document.getCatalog()->getPage(0);
    pdf::PDFFontCache referenceCache(32, 32);
    pdf::PDFFontCache sharedCache(32, 32);
    referenceCache.setDocument(pdf::PDFModifiedDocument(&document, nullptr));
    sharedCache.setDocument(pdf::PDFModifiedDocument(&document, nullptr));

    auto render = [&](pdf::PDFFontCache& cache, QString& error)
    {
        pdf::PDFCMSGeneric cms;
        pdf::PDFOptionalContentActivity activity(&document, pdf::OCUsage::View, nullptr);
        GlyphProcessor processor(page, &document, &cache, nullptr, &cms, &activity,
                                 QTransform(), pdf::PDFMeshQualitySettings());
        processor.image.fill(Qt::white);
        const auto errors = processor.processContents();
        if (!errors.isEmpty() || processor.paintedGlyphs != 1 || processor.clippedPaths != 1)
        {
            error = QStringLiteral("Render errors: %1, painted glyphs: %2, clipped paths: %3")
                        .arg(errors.size()).arg(processor.paintedGlyphs).arg(processor.clippedPaths);
        }
        return processor.image;
    };

    QString referenceError;
    const QImage reference = render(referenceCache, referenceError);
    QVERIFY2(referenceError.isEmpty(), qPrintable(referenceError));
    QImage blank(reference.size(), reference.format());
    blank.fill(Qt::white);
    QVERIFY(reference != blank);

    constexpr int threadCount = 8;
    std::barrier start(threadCount);
    std::vector<QString> errors(threadCount);
    std::vector<std::thread> threads;
    for (int i = 0; i < threadCount; ++i)
    {
        threads.emplace_back([&, i]()
        {
            start.arrive_and_wait();
            for (int iteration = 0; iteration < 64; ++iteration)
            {
                const QImage image = render(sharedCache, errors[i]);
                if (image != reference)
                {
                    errors[i] = QStringLiteral("Concurrent glyph rendering differs from the reference");
                }
                if (!errors[i].isEmpty())
                {
                    break;
                }
            }
        });
    }
    for (std::thread& thread : threads)
    {
        thread.join();
    }
    for (const QString& error : errors)
    {
        QVERIFY2(error.isEmpty(), qPrintable(error));
    }
}

void ContentRenderingTest::fontsRemovedFromCacheAreReleased_data()
{
    QTest::addColumn<QByteArray>("textRenderingMode");
    QTest::addColumn<bool>("isPainted");

    // Painted text creates the painter paths of the glyphs in the processor
    QTest::newRow("fill") << QByteArray("0 Tr") << true;
    QTest::newRow("invisible") << QByteArray("3 Tr") << false;
    QTest::newRow("clip") << QByteArray("7 Tr") << false;
}

void ContentRenderingTest::fontsRemovedFromCacheAreReleased()
{
    // A content processor must not own the realized fonts of the texts it has drawn.
    // The page content switches between more font sizes, than the font cache can hold,
    // so the cache removes the fonts again and again, and a removed font must be released.
    // Otherwise a short page content holds one instance of the font for each change
    // of the font (about a half of megabyte each). Painter paths of the glyphs, which
    // the processor stores, must not hold the fonts, and paths of a released font must
    // not be used for a font created later.
    QFETCH(QByteArray, textRenderingMode);
    QFETCH(bool, isPainted);

    class FontProcessor : public pdf::PDFPageContentProcessor
    {
    public:
        using PDFPageContentProcessor::PDFPageContentProcessor;

        const pdf::PDFFontCache* fontCache = nullptr;
        std::vector<QWeakPointer<pdf::PDFRealizedFont>> fonts;
        std::vector<pdf::PDFReal> outlineHeights;
        std::vector<pdf::PDFReal> pathHeights;

    protected:
        void performOutputCharacter(const pdf::PDFTextCharacterInfo& info) override
        {
            const pdf::PDFPageContentProcessorState* state = getGraphicState();
            fonts.emplace_back(fontCache->getRealizedFont(state->getTextFont(), state->getTextFontSize(), this));
            outlineHeights.push_back(info.outline ? info.outline->getBoundingRect().height() / state->getTextFontSize() : 0.0);
        }

        void performPathPainting(const QPainterPath& path, bool, bool, bool text, Qt::FillRule) override
        {
            if (text)
            {
                pathHeights.push_back(path.boundingRect().height() / getGraphicState()->getTextFontSize());
            }
        }
    };

    constexpr int characterCount = 256;
    constexpr int fontSizeCount = 64;
    constexpr size_t cacheLimit = 8;

    QByteArray pageContent = "BT " + textRenderingMode + " ";
    for (int i = 0; i < characterCount; ++i)
    {
        pageContent += "/F1 " + QByteArray::number(12 + i % fontSizeCount) + " Tf (A) Tj\n";
    }
    pageContent += "ET";

    pdf::PDFDocument document = createDocumentWithText(pageContent);
    pdf::PDFFontCache fontCache(cacheLimit, cacheLimit);
    pdf::PDFICCProfileCache iccProfileCache;
    fontCache.setDocument(pdf::PDFModifiedDocument(&document, nullptr));
    iccProfileCache.setDocument(pdf::PDFModifiedDocument(&document, nullptr));

    pdf::PDFCMSGeneric cms;
    pdf::PDFOptionalContentActivity activity(&document, pdf::OCUsage::View, nullptr);
    FontProcessor processor(document.getCatalog()->getPage(0), &document, &fontCache, &iccProfileCache, &cms, &activity,
                            QTransform(), pdf::PDFMeshQualitySettings());
    processor.fontCache = &fontCache;
    const QList<pdf::PDFRenderError> errors = processor.processContents();
    QVERIFY2(errors.isEmpty(), qPrintable(errors.isEmpty() ? QString() : errors.front().message));
    QCOMPARE(processor.fonts.size(), size_t(characterCount));

    // The processor still exists, but only the fonts stored in the cache are living
    std::set<const pdf::PDFRealizedFont*> livingFonts;
    for (const QWeakPointer<pdf::PDFRealizedFont>& font : processor.fonts)
    {
        if (pdf::PDFRealizedFontPointer livingFont = font.toStrongRef())
        {
            livingFonts.insert(livingFont.data());
        }
    }
    QVERIFY(!livingFonts.empty());
    QVERIFY2(livingFonts.size() <= cacheLimit + 1, qPrintable(QString("Living fonts: %1").arg(livingFonts.size())));

    // Glyphs are valid, when they are used: the same glyph has the same shape for each size
    // of the font. A path created for a font of another size would have a different height.
    auto verifyHeights = [](const std::vector<pdf::PDFReal>& heights)
    {
        QVERIFY(heights.front() > 0.5 && heights.front() < 1.0);
        for (const pdf::PDFReal height : heights)
        {
            QVERIFY2(qAbs(height - heights.front()) < 0.01 * heights.front(), qPrintable(QString("Height %1, expected %2").arg(height).arg(heights.front())));
        }
    };

    QCOMPARE(processor.outlineHeights.size(), size_t(characterCount));
    verifyHeights(processor.outlineHeights);
    if (QTest::currentTestFailed())
    {
        return;
    }

    QCOMPARE(processor.pathHeights.size(), isPainted ? size_t(characterCount) : size_t(0));
    if (isPainted)
    {
        verifyHeights(processor.pathHeights);
    }
}

void ContentRenderingTest::minusSignInTheMiddleOfNumberIsIgnored()
{
    // Issue #223 - the malformed number "0.00-90" (minus sign in the middle of
    // the number) must be read as the number 0.0090, as other PDF readers do.
    // If the number is rejected, the clipping path loses two of its points and
    // becomes a triangle, which hides a half of the clipped content.
    QByteArray pageContent = "q 0.00-90 0.00-90 m 100 0.00-90 l 100 100 l 0.00-90 100 l h W* n "
                             "0 0 1 rg 0 0 200 200 re f Q";

    pdf::PDFDocument document = createDocumentWithText(pageContent);

    QList<pdf::PDFRenderError> errors;
    const QImage image = renderPage(&document, &errors);
    QVERIFY(errors.isEmpty());
    QCOMPARE(getPageColor(image, QPointF(90, 10)), QColor(Qt::blue));
    QCOMPARE(getPageColor(image, QPointF(10, 90)), QColor(Qt::blue));
    QCOMPARE(getPageColor(image, QPointF(150, 150)), QColor(Qt::white));
}

void ContentRenderingTest::invalidTokenKeepsPreviousOperands()
{
    // The token "1.2.3" can't be read. Operands read before it must not be
    // discarded - the rectangle operator reads the first four operands and
    // the invalid token is an extra operand, which is not read at all.
    QByteArray pageContent = "0 0 1 rg 20 30 60 40 1.2.3 re f";

    pdf::PDFDocument document = createDocumentWithText(pageContent);

    QList<pdf::PDFRenderError> errors;
    const QImage image = renderPage(&document, &errors);
    QCOMPARE(errors.size(), 1);
    QCOMPARE(getPageColor(image, QPointF(50, 50)), QColor(Qt::blue));

    // The rectangle is [20 30 80 70]
    QCOMPARE(getPageColor(image, QPointF(21, 31)), QColor(Qt::blue));
    QCOMPARE(getPageColor(image, QPointF(79, 69)), QColor(Qt::blue));
    QCOMPARE(getPageColor(image, QPointF(10, 10)), QColor(Qt::white));
    QCOMPARE(getPageColor(image, QPointF(82, 50)), QColor(Qt::white));
    QCOMPARE(getPageColor(image, QPointF(50, 72)), QColor(Qt::white));
}

void ContentRenderingTest::invalidTokenInvalidatesOperator()
{
    // The operator, which reads the invalid token "1.2.3", must not be executed.
    // The rest of the invalid token (".3") must not be read as another operand,
    // otherwise the first rectangle is painted with wrong operands (0.3 30 60 40).
    // Operators, which don't read the invalid token, are executed - if the 'Q'
    // operator were not executed, the second rectangle would be translated.
    // The invalid token at the end of the content stream is harmless.
    QByteArray pageContent = "0 0 1 rg "
                             "20 1.2.3 30 60 40 re f "
                             "q 1 0 0 1 -100 0 cm 1.2.3 Q "
                             "120 120 40 40 re f "
                             "1.2.3";

    pdf::PDFDocument document = createDocumentWithText(pageContent);

    QList<pdf::PDFRenderError> errors;
    const QImage image = renderPage(&document, &errors);
    QCOMPARE(errors.size(), 4);
    QCOMPARE(getPageColor(image, QPointF(10, 50)), QColor(Qt::white));
    QCOMPARE(getPageColor(image, QPointF(40, 50)), QColor(Qt::white));
    QCOMPARE(getPageColor(image, QPointF(40, 140)), QColor(Qt::white));
    QCOMPARE(getPageColor(image, QPointF(140, 140)), QColor(Qt::blue));
}

void ContentRenderingTest::textColors()
{
    // Issue #337 - the fill color set inside of a text object is the color of the path after it
    const pdf::PDFDocument document = Documents::createTextColorsDocument();
    QCOMPARE(getPageColor(renderPage(&document), QPointF(165, 35)), QColor(0, 255, 0));
}

void ContentRenderingTest::formShading()
{
    // Issue #337 - the shading painted by a form is the one of the resources of the form
    const pdf::PDFDocument document = Documents::createFormShadingDocument();
    QList<pdf::PDFRenderError> errors;
    const QImage image = renderPage(&document, &errors);
    QVERIFY(errors.isEmpty());

    // The page shading goes from red to blue, the form shading from green to yellow
    const QColor leftColor = getPageColor(image, QPointF(25, 50));
    const QColor rightColor = getPageColor(image, QPointF(175, 50));
    const QColor formColor = getPageColor(image, QPointF(100, 115));
    QVERIFY2(leftColor.red() > 200 && leftColor.blue() < 55, qPrintable(leftColor.name()));
    QVERIFY2(rightColor.blue() > 200 && rightColor.red() < 55, qPrintable(rightColor.name()));
    QVERIFY2(formColor.green() > 200 && formColor.blue() < 55, qPrintable(formColor.name()));
    QCOMPARE(getPageColor(image, QPointF(100, 100)), QColor(Qt::white));
}

void ContentRenderingTest::shadingSpace_data()
{
    using Variant = Documents::ShadingSpaceVariant;

    QTest::addColumn<Variant>("variant");

    QTest::newRow("name") << Variant::Name;
    QTest::newRow("separation") << Variant::Separation;
    QTest::newRow("DeviceN") << Variant::DeviceN;
    QTest::newRow("ICC alternate") << Variant::IccAlternate;
}

void ContentRenderingTest::shadingSpace()
{
    // Issue #337 - the color space of a shading painted by a form can depend on a color space
    // resource of the form; the same name denotes another color space in the page resources
    QFETCH(Documents::ShadingSpaceVariant, variant);

    const pdf::PDFDocument document = Documents::createShadingSpaceDocument(variant);
    QList<pdf::PDFRenderError> errors;
    const QImage image = renderPage(&document, &errors);
    QVERIFY2(errors.isEmpty(), qPrintable(errors.isEmpty() ? QString() : errors.front().message));

    // The shading goes from red to blue
    const QColor leftColor = getPageColor(image, QPointF(25, 100));
    const QColor rightColor = getPageColor(image, QPointF(175, 100));
    QVERIFY2(leftColor.red() > 200 && leftColor.green() < 55 && leftColor.blue() < 55, qPrintable(leftColor.name()));
    QVERIFY2(rightColor.blue() > 200 && rightColor.green() < 55 && rightColor.red() < 55, qPrintable(rightColor.name()));
}

void ContentRenderingTest::transparencyGroups_data()
{
    using Variant = Documents::GroupVariant;
    using Samples = QList<std::pair<QPointF, QColor>>;

    QTest::addColumn<Variant>("variant");
    QTest::addColumn<Samples>("samples");

    // Issue #337. The white square of the group multiplied with the gray one below it stays gray
    QTest::newRow("multiplied") << Variant::Multiplied << Samples{ { QPointF(30, 30), QColor(128, 128, 128) }, { QPointF(60, 60), QColor(128, 128, 128) }, { QPointF(100, 100), QColor(128, 0, 0) } };

    // The blue square covers the red one inside of the group, then the composed group is multiplied
    // with the white page and painted with the half opacity: the overlap is light blue, not violet
    QTest::newRow("composed") << Variant::Composed << Samples{ { QPointF(30, 30), QColor(255, 128, 128) }, { QPointF(100, 100), QColor(128, 128, 255) }, { QPointF(170, 170), QColor(128, 128, 255) } };

    // The tip of the miter join is above the path (the path ends at y = 160)
    QTest::newRow("miter join") << Variant::MiterJoin << Samples{ { QPointF(100, 175), QColor(128, 128, 255) }, { QPointF(150, 100), QColor(Qt::white) } };

    // The blue square is multiplied with the transparent backdrop of its isolated group (it stays
    // blue), then it covers the red one
    QTest::newRow("nested") << Variant::Nested << Samples{ { QPointF(30, 30), QColor(255, 128, 128) }, { QPointF(100, 100), QColor(128, 128, 255) } };
}

void ContentRenderingTest::transparencyGroups()
{
    using Samples = QList<std::pair<QPointF, QColor>>;
    QFETCH(Documents::GroupVariant, variant);
    QFETCH(Samples, samples);

    const pdf::PDFDocument document = Documents::createGroupDocument(variant);
    const QImage image = renderPageWithTransparency(&document);
    for (const auto& [point, expected] : std::as_const(samples))
    {
        const QColor color = getPageColor(image, point);
        QVERIFY2(isColor(color, expected, 4), qPrintable(QStringLiteral("(%1, %2): %3").arg(point.x()).arg(point.y()).arg(color.name())));
    }
}

void ContentRenderingTest::transparencyGroupColorSpace_data()
{
    QTest::addColumn<Documents::GroupVariant>("variant");

    QTest::newRow("DeviceGray") << Documents::GroupVariant::GraySpace;
    QTest::newRow("name of the form resources") << Documents::GroupVariant::LocalGraySpace;
}

void ContentRenderingTest::transparencyGroupColorSpace()
{
    // Issue #337 - the colors of a transparency group are converted into the blending color space
    // of the group, so the red square of the group with the gray color space is gray
    QFETCH(Documents::GroupVariant, variant);

    const pdf::PDFDocument document = Documents::createGroupDocument(variant);
    const QColor color = getPageColor(renderPageWithTransparency(&document), QPointF(100, 100));
    QVERIFY2(color.red() == color.green() && color.green() == color.blue() && color.red() < 128, qPrintable(color.name()));
}

void ContentRenderingTest::colorSpacesOfTheSameNameAreNotMixed()
{
    // Color spaces selected by a name are cached during processing of the page content.
    // The page and the form XObject have a color space of the same name in their own
    // resources, but each of them is a different color space. The page selects its
    // color space again, when the form is painted.
    QByteArray pageContent = "/CS0 cs 1 0 0 sc 0 0 100 100 re f /Fm1 Do /CS0 cs 0 0 1 sc 100 100 100 100 re f";
    QByteArray formContent = "/CS0 cs 0.5 sc 100 0 100 100 re f";

    pdf::PDFDocument document = Documents::createDocument(pageContent, [&formContent](pdf::PDFDocumentBuilder* builder)
    {
        pdf::PDFObject formResources = Documents::createDictionaryObject({ { "ColorSpace", Documents::createDictionaryObject({ { "CS0", pdf::PDFObject::createName("DeviceGray") } }) } });

        pdf::PDFObject formObject = Documents::addStreamObject(builder, { { "Type", pdf::PDFObject::createName("XObject") },
                                                               { "Subtype", pdf::PDFObject::createName("Form") },
                                                               { "BBox", Documents::createNumberArrayObject({ 0, 0, 200, 200 }) },
                                                               { "Resources", formResources } }, formContent);

        pdf::PDFDictionaryBuilder resources;
        resources.addEntry(pdf::PDFInplaceOrMemoryString("XObject"), Documents::createDictionaryObject({ { "Fm1", formObject } }));
        resources.addEntry(pdf::PDFInplaceOrMemoryString("ColorSpace"), Documents::createDictionaryObject({ { "CS0", pdf::PDFObject::createName("DeviceRGB") } }));
        return resources;
    });

    QList<pdf::PDFRenderError> errors;
    const QImage image = renderPage(&document, &errors);
    QVERIFY2(errors.isEmpty(), qPrintable(errors.isEmpty() ? QString() : errors.front().message));

    const QColor pageColor1 = getPageColor(image, QPointF(50, 50));
    QVERIFY2(pageColor1.red() > 200 && pageColor1.green() < 50 && pageColor1.blue() < 50, qPrintable(pageColor1.name()));

    const QColor formColor = getPageColor(image, QPointF(150, 50));
    QVERIFY2(formColor.red() == formColor.green() && formColor.green() == formColor.blue() && formColor.red() > 80 && formColor.red() < 180, qPrintable(formColor.name()));

    const QColor pageColor2 = getPageColor(image, QPointF(150, 150));
    QVERIFY2(pageColor2.red() < 50 && pageColor2.green() < 50 && pageColor2.blue() > 200, qPrintable(pageColor2.name()));
}

void ContentRenderingTest::iccProfileIsSharedByColorSpaces()
{
    // Decoded ICC profiles are cached, because a single profile is usually referenced
    // by the color spaces of all pages. The cache must not mix the profiles: color spaces
    // created from the same stream are equal (they have the same profile), also when they
    // are created repeatedly, and color space of another profile is different.
    const QByteArray iccProfile = QColorSpace(QColorSpace::SRgb).iccProfile();
    const QByteArray otherIccProfile = QColorSpace(QColorSpace::DisplayP3).iccProfile();
    QVERIFY(!iccProfile.isEmpty());
    QVERIFY(!otherIccProfile.isEmpty());
    QVERIFY(iccProfile != otherIccProfile);

    QByteArray pageContent = "/CS0 cs 1 0 0 sc 0 0 100 100 re f /CS1 cs 0 1 0 sc 100 0 100 100 re f /CS2 cs 0 0 1 sc 0 100 100 100 re f /CS0 cs 1 0 0 sc 100 100 100 100 re f";

    pdf::PDFDocument document = Documents::createDocument(pageContent, [&iccProfile, &otherIccProfile](pdf::PDFDocumentBuilder* builder)
    {
        pdf::PDFObject profileObject = Documents::addStreamObject(builder, { { "N", pdf::PDFObject::createInteger(3) } }, iccProfile);
        pdf::PDFObject otherProfileObject = Documents::addStreamObject(builder, { { "N", pdf::PDFObject::createInteger(3) } }, otherIccProfile);

        auto createColorSpaceObject = [](const pdf::PDFObject& profile)
        {
            pdf::PDFArrayBuilder colorSpace;
            colorSpace.appendItem(pdf::PDFObject::createName("ICCBased"));
            colorSpace.appendItem(profile);
            return pdf::PDFObject::createArray(std::move(colorSpace));
        };

        pdf::PDFDictionaryBuilder resources;
        resources.addEntry(pdf::PDFInplaceOrMemoryString("ColorSpace"), Documents::createDictionaryObject({ { "CS0", createColorSpaceObject(profileObject) },
                                                                                                 { "CS1", createColorSpaceObject(profileObject) },
                                                                                                 { "CS2", createColorSpaceObject(otherProfileObject) } }));
        return resources;
    });

    const pdf::PDFObject& resources = document.getObject(document.getCatalog()->getPage(0)->getResources());
    QVERIFY(resources.isDictionary());
    const pdf::PDFDictionary* colorSpaceDictionary = document.getDictionaryFromObject(resources.getDictionary()->get("ColorSpace"));
    QVERIFY(colorSpaceDictionary);

    pdf::PDFICCProfileCache iccProfileCache;
    iccProfileCache.setDocument(&document);

    auto createColorSpace = [&document, &iccProfileCache, colorSpaceDictionary](const char* name)
    {
        return pdf::PDFAbstractColorSpace::createColorSpace(colorSpaceDictionary, &document, &iccProfileCache, pdf::PDFObject::createName(name));
    };

    pdf::PDFColorSpacePointer colorSpace0 = createColorSpace("CS0");
    pdf::PDFColorSpacePointer colorSpace0Again = createColorSpace("CS0");
    pdf::PDFColorSpacePointer colorSpace1 = createColorSpace("CS1");
    pdf::PDFColorSpacePointer colorSpace2 = createColorSpace("CS2");
    QVERIFY(colorSpace0 && colorSpace0Again && colorSpace1 && colorSpace2);

    QCOMPARE(colorSpace0->getColorSpace(), pdf::PDFAbstractColorSpace::ColorSpace::ICCBased);
    QCOMPARE(colorSpace2->getColorSpace(), pdf::PDFAbstractColorSpace::ColorSpace::ICCBased);
    QVERIFY(colorSpace0->equals(colorSpace0Again.data()));
    QVERIFY(colorSpace0->equals(colorSpace1.data()));
    QVERIFY(!colorSpace0->equals(colorSpace2.data()));
    QVERIFY(colorSpace2->equals(createColorSpace("CS2").data()));

    // The same profile stream in another document (copy of the document shares the objects),
    // with the cache of the first document and without a cache
    pdf::PDFDocument documentCopy = document;
    QVERIFY(colorSpace0->equals(pdf::PDFAbstractColorSpace::createColorSpace(colorSpaceDictionary, &documentCopy, &iccProfileCache, pdf::PDFObject::createName("CS0")).data()));
    QVERIFY(colorSpace0->equals(pdf::PDFAbstractColorSpace::createColorSpace(colorSpaceDictionary, &documentCopy, nullptr, pdf::PDFObject::createName("CS0")).data()));

    const QImage image = renderPage(&document);

    const QColor color0 = getPageColor(image, QPointF(50, 50));
    QVERIFY2(color0.red() > 200 && color0.green() < 80 && color0.blue() < 80, qPrintable(color0.name()));

    const QColor color1 = getPageColor(image, QPointF(150, 50));
    QVERIFY2(color1.red() < 80 && color1.green() > 200 && color1.blue() < 80, qPrintable(color1.name()));

    const QColor color2 = getPageColor(image, QPointF(50, 150));
    QVERIFY2(color2.red() < 80 && color2.green() < 80 && color2.blue() > 200, qPrintable(color2.name()));

    QCOMPARE(getPageColor(image, QPointF(150, 150)), color0);
}

void ContentRenderingTest::iccProfileOfAnotherDocumentVersion()
{
    // Decoded data of a stream depend also on the objects of the document, to which the
    // stream refers. Filter of the stream with the profile is an indirect object here,
    // and the second version of the document changes the filter, while the stream itself
    // is shared by both versions. Decoded profiles are stored in a cache, and the second
    // version must not get the profile decoded by the first one (and vice versa). The data
    // are not a valid ICC profile, only the decoding is tested.
    pdf::PDFDocumentBuilder builder;
    builder.createDocument();
    const pdf::PDFObjectReference filterReference = builder.addObject(pdf::PDFObject::createName("ASCIIHexDecode"));

    pdf::PDFDictionaryBuilder dictionary;
    dictionary.addEntry(pdf::PDFInplaceOrMemoryString("N"), pdf::PDFObject::createInteger(3));
    dictionary.addEntry(pdf::PDFInplaceOrMemoryString("Filter"), pdf::PDFObject::createReference(filterReference));
    const pdf::PDFObjectReference streamReference = builder.addObject(pdf::PDFObject::createStream(pdf::PDFStream(std::move(dictionary), QByteArray("4142>"))));
    pdf::PDFDocument firstDocument = builder.build();

    pdf::PDFDocumentBuilder editor(&firstDocument);
    editor.setObject(filterReference, pdf::PDFObject());
    pdf::PDFDocument secondDocument = editor.build();

    const pdf::PDFObject& firstStreamObject = firstDocument.getObjectByReference(streamReference);
    const pdf::PDFObject& secondStreamObject = secondDocument.getObjectByReference(streamReference);
    QVERIFY(firstStreamObject.isStream() && secondStreamObject.isStream());
    QCOMPARE(firstStreamObject.getStream(), secondStreamObject.getStream());

    const QByteArray firstData("AB");
    const QByteArray secondData("4142>");
    QCOMPARE(firstDocument.getDecodedStream(firstStreamObject.getStream()), firstData);
    QCOMPARE(secondDocument.getDecodedStream(secondStreamObject.getStream()), secondData);
    QCOMPARE(pdf::PDFICCProfileCache::decodeProfile(&firstDocument, firstStreamObject).data, firstData);
    QCOMPARE(pdf::PDFICCProfileCache::decodeProfile(&secondDocument, secondStreamObject).data, secondData);

    // The cache belongs to the first version. Its profile is stored (the same data are
    // returned), profile of another document is decoded by its own document.
    pdf::PDFICCProfileCache iccProfileCache;
    iccProfileCache.setDocument(&firstDocument);

    for (int i = 0; i < 2; ++i)
    {
        const pdf::PDFDecodedICCProfile firstProfile = iccProfileCache.getProfile(&firstDocument, firstStreamObject);
        const pdf::PDFDecodedICCProfile firstProfileAgain = iccProfileCache.getProfile(&firstDocument, firstStreamObject);
        const pdf::PDFDecodedICCProfile secondProfile = iccProfileCache.getProfile(&secondDocument, secondStreamObject);
        QCOMPARE(firstProfile.data, firstData);
        QCOMPARE(secondProfile.data, secondData);
        QCOMPARE(firstProfile.checksum, QCryptographicHash::hash(firstData, QCryptographicHash::Md5));
        QCOMPARE(secondProfile.checksum, QCryptographicHash::hash(secondData, QCryptographicHash::Md5));
        QCOMPARE(firstProfileAgain.data.constData(), firstProfile.data.constData());
    }

    // The same pointer is set again (a new version of a document can be created at the address
    // of the old one, so the pointer cannot tell them apart) - stored profiles are removed too
    const pdf::PDFDecodedICCProfile storedFirstProfile = iccProfileCache.getProfile(&firstDocument, firstStreamObject);
    iccProfileCache.setDocument(&firstDocument);
    const pdf::PDFDecodedICCProfile decodedFirstProfile = iccProfileCache.getProfile(&firstDocument, firstStreamObject);
    QCOMPARE(decodedFirstProfile.data, firstData);
    QVERIFY(decodedFirstProfile.data.constData() != storedFirstProfile.data.constData());
    QCOMPARE(iccProfileCache.getProfile(&firstDocument, firstStreamObject).data.constData(), decodedFirstProfile.data.constData());

    // The cache is set to the second version: profiles of the first version are removed,
    // and a profile of the first version is not stored anymore (it is decoded for each call)
    iccProfileCache.setDocument(&secondDocument);
    QCOMPARE(iccProfileCache.getProfile(&secondDocument, secondStreamObject).data, secondData);
    QCOMPARE(iccProfileCache.getProfile(&secondDocument, secondStreamObject).data, secondData);

    const pdf::PDFDecodedICCProfile foreignProfile = iccProfileCache.getProfile(&firstDocument, firstStreamObject);
    const pdf::PDFDecodedICCProfile foreignProfileAgain = iccProfileCache.getProfile(&firstDocument, firstStreamObject);
    QCOMPARE(foreignProfile.data, firstData);
    QCOMPARE(foreignProfileAgain.data, firstData);
    QVERIFY(foreignProfileAgain.data.constData() != foreignProfile.data.constData());
    QCOMPARE(iccProfileCache.getProfile(&secondDocument, secondStreamObject).data, secondData);

    // Color spaces created from the shared stream by a single cache, which is set to each
    // version of the document, before the version is processed
    auto createColorSpace = [](const pdf::PDFDocument& document, const pdf::PDFICCProfileCache* cache, pdf::PDFObject profile)
    {
        pdf::PDFArrayBuilder colorSpace;
        colorSpace.appendItem(pdf::PDFObject::createName("ICCBased"));
        colorSpace.appendItem(std::move(profile));
        return pdf::PDFAbstractColorSpace::createColorSpace(nullptr, &document, cache, pdf::PDFObject::createArray(std::move(colorSpace)));
    };

    iccProfileCache.setDocument(&firstDocument);
    pdf::PDFColorSpacePointer firstColorSpace = createColorSpace(firstDocument, &iccProfileCache, pdf::PDFObject::createReference(streamReference));

    // The cache of the first version used for the second version by mistake
    pdf::PDFColorSpacePointer secondColorSpaceOfForeignCache = createColorSpace(secondDocument, &iccProfileCache, pdf::PDFObject::createReference(streamReference));

    iccProfileCache.setDocument(&secondDocument);
    pdf::PDFColorSpacePointer secondColorSpace = createColorSpace(secondDocument, &iccProfileCache, pdf::PDFObject::createReference(streamReference));

    // Color space created without a cache from a copy of the stream
    pdf::PDFColorSpacePointer expectedSecondColorSpace = createColorSpace(secondDocument, nullptr, pdf::PDFObject::createStream(pdf::PDFStream(*secondStreamObject.getStream())));
    QVERIFY(firstColorSpace && secondColorSpace && secondColorSpaceOfForeignCache && expectedSecondColorSpace);

    QVERIFY(!secondColorSpace->equals(firstColorSpace.data()));
    QVERIFY(secondColorSpace->equals(expectedSecondColorSpace.data()));
    QVERIFY(secondColorSpaceOfForeignCache->equals(expectedSecondColorSpace.data()));
    QVERIFY(firstColorSpace->equals(createColorSpace(firstDocument, nullptr, pdf::PDFObject::createReference(streamReference)).data()));
}

void ContentRenderingTest::curvedClip()
{
    // Issue #204 - if the clipping by the ring, by the boxes of the forms and by the band is lost,
    // the logo becomes a solid rectangle
    const pdf::PDFDocument document = Documents::createCurvedClipDocument();
    QList<pdf::PDFRenderError> errors;
    const QImage image = renderPage(&document, &errors);
    QVERIFY(errors.isEmpty());

    QCOMPARE(getPageColor(image, QPointF(132.5, 110.0)), QColor(Qt::blue));  // The ring inside of the band
    QCOMPARE(getPageColor(image, QPointF(95.0, 110.0)), QColor(Qt::white));  // The hole
    QCOMPARE(getPageColor(image, QPointF(132.5, 80.0)), QColor(Qt::white));  // The ring below the band
    QCOMPARE(getPageColor(image, QPointF(152.5, 110.0)), QColor(Qt::white)); // The band outside of the ring
}

QTEST_MAIN(ContentRenderingTest)

#include "tst_contentrenderingtest.moc"
