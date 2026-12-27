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

// Draws the icon of the application in the sizes, which the packages need (CMakeLists.txt)

#include <QBuffer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QPainter>
#include <QSvgRenderer>
#include <QtEndian>

#include <cstdio>

class AppIconGenerator
{
public:
    AppIconGenerator() = delete;

    /// The two pictures of the icon: the small one is made for the sizes up to SMALL_SIZE
    struct Pictures
    {
        QSvgRenderer picture;
        QSvgRenderer smallPicture;
    };

    static constexpr int SMALL_SIZE = 48;

    /// Draws the picture of the size into a square, in the middle, with its aspect ratio
    static QImage draw(Pictures& pictures, int size)
    {
        QSvgRenderer& renderer = size <= SMALL_SIZE ? pictures.smallPicture : pictures.picture;
        QImage image(size, size, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        const QSizeF pictureSize = renderer.viewBoxF().size().scaled(size, size, Qt::KeepAspectRatio);
        QPainter painter(&image);
        painter.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        renderer.render(&painter, QRectF(QPointF((size - pictureSize.width()) / 2, (size - pictureSize.height()) / 2), pictureSize));
        painter.end();
        return image.convertToFormat(QImage::Format_ARGB32);
    }

    static QByteArray toPng(const QImage& image)
    {
        QByteArray data;
        QBuffer buffer(&data);
        buffer.open(QBuffer::WriteOnly);
        image.save(&buffer, "PNG");
        return data;
    }

    template<typename Integer>
    static void append(QByteArray& data, Integer value)
    {
        const Integer littleEndian = qToLittleEndian(value);
        data.append(reinterpret_cast<const char*>(&littleEndian), sizeof(littleEndian));
    }

    /// Image of an icon as a bitmap: BITMAPINFOHEADER, the pixels from the bottom and an empty mask
    static QByteArray toIconBitmap(const QImage& image)
    {
        const int size = image.width();
        const int maskStride = (size + 31) / 32 * 4;
        QByteArray data;
        append<quint32>(data, 40);
        append<qint32>(data, size);
        append<qint32>(data, 2 * size);     // The height of the pixels and of the mask
        append<quint16>(data, 1);
        append<quint16>(data, 32);
        append<quint32>(data, 0);
        append<quint32>(data, quint32(size * (size * 4 + maskStride)));
        data.append(16, '\0');
        for (int y = size - 1; y >= 0; --y)
        {
            const QRgb* line = reinterpret_cast<const QRgb*>(image.constScanLine(y));
            for (int x = 0; x < size; ++x)
            {
                append<quint32>(data, line[x]);
            }
        }
        data.append(size * maskStride, '\0');
        return data;
    }

    /// The images from 256 pixels are PNG in the icon, as Windows writes them; the smaller ones are bitmaps
    static QByteArray toIcon(Pictures& pictures, const QStringList& sizes)
    {
        QByteArray directory;
        QByteArray images;
        append<quint16>(directory, 0);
        append<quint16>(directory, 1);
        append<quint16>(directory, quint16(sizes.size()));
        const qsizetype directorySize = 6 + 16 * sizes.size();
        for (const QString& sizeText : sizes)
        {
            const int size = sizeText.toInt();
            const QImage image = draw(pictures, size);
            const QByteArray data = size >= 256 ? toPng(image) : toIconBitmap(image);
            append<quint8>(directory, quint8(size >= 256 ? 0 : size));
            append<quint8>(directory, quint8(size >= 256 ? 0 : size));
            append<quint16>(directory, 0);
            append<quint16>(directory, 1);
            append<quint16>(directory, 32);
            append<quint32>(directory, quint32(data.size()));
            append<quint32>(directory, quint32(directorySize + images.size()));
            images += data;
        }
        return directory + images;
    }
};

int main(int argc, char* argv[])
{
    // Nothing is shown: the pictures are drawn also without a screen
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication application(argc, argv);
    const QStringList arguments = application.arguments();
    if (arguments.size() < 5 || arguments.size() % 2 != 1)
    {
        std::fprintf(stderr, "Usage: AppIconGenerator picture.svg small-picture.svg (file.png size | file.ico size,size,...)...\n");
        return 2;
    }

    AppIconGenerator::Pictures pictures;
    if (!pictures.picture.load(arguments[1]) || !pictures.smallPicture.load(arguments[2]))
    {
        std::fprintf(stderr, "The picture %s or %s cannot be read.\n", qPrintable(arguments[1]), qPrintable(arguments[2]));
        return 1;
    }

    for (qsizetype i = 3; i < arguments.size(); i += 2)
    {
        const QStringList sizes = arguments[i + 1].split(QLatin1Char(','));
        for (const QString& size : sizes)
        {
            if (size.toInt() < 1 || size.toInt() > 1024)
            {
                std::fprintf(stderr, "The size %s is not valid.\n", qPrintable(size));
                return 2;
            }
        }

        const bool isIcon = arguments[i].endsWith(QLatin1String(".ico"));
        const QByteArray data = isIcon ? AppIconGenerator::toIcon(pictures, sizes) : AppIconGenerator::toPng(AppIconGenerator::draw(pictures, sizes.front().toInt()));
        QDir().mkpath(QFileInfo(arguments[i]).absolutePath());
        QFile file(arguments[i]);
        if (!file.open(QFile::WriteOnly) || file.write(data) != data.size())
        {
            std::fprintf(stderr, "The file %s cannot be written.\n", qPrintable(arguments[i]));
            return 1;
        }
        std::printf("%s\n", qPrintable(arguments[i]));
    }
    return 0;
}
