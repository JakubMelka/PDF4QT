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

#ifndef SVGTESTSAMPLES_H
#define SVGTESTSAMPLES_H

#include <QBuffer>
#include <QByteArray>
#include <QColor>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QString>

namespace pdftest
{

/// SVG pictures, which name files beside themselves: a magenta picture and a style sheet with a magenta fill in the
/// temporary folder of the test. Everything the SVG draws by itself is green, so a magenta pixel says that a file named
/// by the SVG was read. No sample names a host or a network path.
class SvgTestSamples
{
public:
    SvgTestSamples() = delete;

    static QByteArray png(const QImage& image)
    {
        QByteArray data;
        QBuffer buffer(&data);
        return buffer.open(QBuffer::WriteOnly) && image.save(&buffer, "PNG") ? data : QByteArray();
    }

    /// A picture 8 x 8 of one color
    static QImage plain(QColor color)
    {
        QImage image(8, 8, QImage::Format_RGB32);
        image.fill(color);
        return image;
    }

    static QString writeFile(const QString& folder, const QString& name, const QByteArray& data)
    {
        const QString filePath = QDir(folder).absoluteFilePath(name);
        QFile file(filePath);
        return file.open(QIODevice::WriteOnly) && file.write(data) == data.size() ? filePath : QString();
    }

    /// The magenta picture, which the SVG names
    static QString writeSecretPicture(const QString& folder) { return writeFile(folder, QStringLiteral("secret.png"), png(plain(QColor(255, 0, 255)))); }

    /// The style sheet, which paints the rectangle of getStyledSvg magenta
    static QString writeSecretStyle(const QString& folder) { return writeFile(folder, QStringLiteral("secret.css"), "rect { fill: #ff00ff }"); }

    /// 40 x 20 pixels: the left half green, over the right half \p content
    static QByteArray svg(const QByteArray& content, const QByteArray& prolog = QByteArray())
    {
        return prolog + "<svg xmlns=\"http://www.w3.org/2000/svg\" xmlns:xlink=\"http://www.w3.org/1999/xlink\" width=\"40\" height=\"20\" viewBox=\"0 0 40 20\">"
               "<rect width=\"20\" height=\"20\" fill=\"#00c800\"/>" + content + "</svg>";
    }

    /// An image over the right half with an address
    static QByteArray image(const QByteArray& address) { return "<image x=\"20\" y=\"0\" width=\"20\" height=\"20\" xlink:href=\"" + address + "\"/>"; }

    static QByteArray dataUrl(const QByteArray& type, const QByteArray& data) { return "data:" + type + ";base64," + data.toBase64(); }

    /// The SVG names the picture of a file
    static QByteArray getPictureSvg(const QString& picturePath) { return svg(image(picturePath.toUtf8())); }

    /// An SVG inside of the SVG names the picture of a file
    static QByteArray getNestedSvg(const QString& picturePath) { return svg(image(dataUrl("image/svg+xml", getPictureSvg(picturePath)))); }

    /// The style sheet of a file paints the right half
    static QByteArray getStyledSvg(const QString& stylePath)
    {
        return svg("<rect x=\"20\" width=\"20\" height=\"20\" fill=\"#00c800\"/>", "<?xml version=\"1.0\"?><?xml-stylesheet type=\"text/css\" href=\"" + stylePath.toUtf8() + "\"?>");
    }

    static int countSecretPixels(const QImage& image) { return countPixels(image, QColor(255, 0, 255)); }
    static int countOwnPixels(const QImage& image) { return countPixels(image, QColor(0, 200, 0)); }

    /// The pixels of a color (a difference of 8 in a channel is the rounding of a color conversion)
    static int countPixels(const QImage& image, QColor color)
    {
        int count = 0;
        for (int y = 0; y < image.height(); ++y)
        {
            for (int x = 0; x < image.width(); ++x)
            {
                const QColor pixel = image.pixelColor(x, y);
                if (pixel.alpha() > 200 && qAbs(pixel.red() - color.red()) <= 8 && qAbs(pixel.green() - color.green()) <= 8 && qAbs(pixel.blue() - color.blue()) <= 8)
                {
                    ++count;
                }
            }
        }
        return count;
    }
};

}   // namespace pdftest

#endif // SVGTESTSAMPLES_H
