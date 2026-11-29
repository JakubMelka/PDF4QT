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

#ifndef CONTENTTESTFONTS_H
#define CONTENTTESTFONTS_H

// The fonts of the platform, as the tests of the content editing see them (RL1-F8). "No font"
// is not "the list of the families is empty": the fontconfig database of Qt on Linux always lists
// "Serif", "Sans Serif" and "Monospace" without a file, and Qt gives its box engine for a family,
// which has no font. A font of the system is a family, which resolves to a raw font with a font
// file: an sfnt table "head" (a required table of every TrueType and OpenType file; the box
// engine has no table). The test is written here, not taken from the product - the
// same idea as the environment test of textCommandsWithoutSystemFont (tst_contenttexttest.cpp).
// The header needs only Qt6::Gui and a QGuiApplication.

#include <QFont>
#include <QFontDatabase>
#include <QRawFont>
#include <QString>
#include <QStringList>

namespace pdftest
{

class ContentTestFonts
{
public:
    /// The family \p family (empty: the default font of the application) resolves to a font with a font file
    static bool isFontWithFile(const QString& family)
    {
        QFont font;
        if (!family.isEmpty())
        {
            font.setFamily(family);
        }
        font.setPixelSize(1000);
        const QRawFont rawFont = QRawFont::fromFont(font);
        return rawFont.isValid() && !rawFont.fontTable("head").isEmpty();
    }

    /// The platform has a font with a font file: the default font or a family of QFontDatabase::families()
    static bool hasFontWithFile()
    {
        if (isFontWithFile(QString()))
        {
            return true;
        }

        const QStringList families = QFontDatabase::families();
        for (const QString& family : families)
        {
            if (isFontWithFile(family))
            {
                return true;
            }
        }
        return false;
    }
};

}   // namespace pdftest

#endif // CONTENTTESTFONTS_H
