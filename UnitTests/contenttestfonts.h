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
//
// The families of the embedded fonts (stage E7). A row about an embedded subset of a TrueType font must not depend on
// the fonts of the machine: it registers its own family as an application font (QFontDatabase::
// addApplicationFontFromData), made of LiberationSans-Regular.ttf of the resources of the library (fonts.qrc, so the
// program links Pdf4QtLibCore) with another "name" table (TrueTypeTestFonts::withTable) - no font file comes into the
// repository and nothing outside of it is read. Each family has ONE face, the regular one:
//   - a regular request of the family resolves to that face: embeddable;
//   - a bold or an italic request of it resolves to the same face with the style synthesized by the system (the rows of
//     tst_truetypetestfontstest.cpp show it): it stays a Type 3 font - the rows of the Type 3 fallback fonts keep
//     their subject by asking for the bold style of the family;
//   - the families with another fsType ("OS/2", the offset 8) are the same file with that one number changed;
//   - the variable family is the same file with an "fvar" table: its regular request resolves to a face, which the
//     embedding refuses as a variable font - a new text in it is a Type 3 font with a plain regular request;
//   - the damaged family is the same file with the first component of the composite glyph 131 ("Á") naming a glyph
//     the font has not: the face is embeddable, a version of "Á" cannot be made (the subsetter refuses the glyph), so
//     the provider switches the face off in the call that first asks for "Á" and gives the characters of that call
//     to a Type 3 font;
//   - the two families without "H" (getNoLetterHFamily) are no file of the repository: TrueTypeTestFonts builds them
//     whole (two glyphs, "cmap", "name", "OS/2", "post").
// The facts of the file a row may use as expected values (read from the file by hand, see the rows of
// tst_truetypetestfontstest.cpp, which check them): 2048 units per em; the glyphs and the advances of U+0020: 3 /
// 569, U+0041 "A": 36 / 1366, U+0042 "B": 37 / 1366, U+0043 "C": 38 / 1479, U+005A "Z": 61 / 1251, U+0061 "a": 68 /
// 1139, U+0062 "b": 69 / 1139, U+0067 "g": 74 / 1139, U+002D: 16 / 682, U+00A0: 98 / 569, U+00AD: 111 / 682, U+00C1
// "Á": 131 / 1366 (a composite glyph), U+0416: 967, U+20AC: 2088; "head" box -1114 -621 2666 2007; "hhea" 1854 /
// -434; "OS/2" weight 400, fsType 0, fsSelection 0x0040, class 0x0805, sCapHeight 1409; "post" angle 0, not fixed.

#include "truetypetestfonts.h"

#include <QFile>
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
    /// The family with one regular face, which may be embedded and subset (fsType 0)
    static QString getEmbeddableFamily() { return QStringLiteral("PDF4QT Test Sans"); }

    /// The same face with fsType 0x0002: the license forbids embedding
    static QString getRestrictedFamily() { return QStringLiteral("PDF4QT Test Restricted"); }

    /// The same face with fsType 0x0100: the license forbids subsetting
    static QString getNoSubsettingFamily() { return QStringLiteral("PDF4QT Test No Subsetting"); }

    /// The same face with an "fvar" table (TrueTypeTestFonts::createFvarTable): for the library a variable font. The
    /// table names one axis and no instance and the file has no "gvar" table, so the system draws the face as it is.
    static QString getVariableFamily() { return QStringLiteral("PDF4QT Test Variable"); }

    /// The file of the font of the repository the families are made of; empty, when the resource is missing
    static QByteArray getRepositoryFontFile()
    {
        QFile file(QStringLiteral(":/fonts/liberation-fonts-ttf/LiberationSans-Regular.ttf"));
        if (!file.open(QIODevice::ReadOnly))
        {
            return QByteArray();
        }
        return file.readAll();
    }

    /// The file of a family: the font of the repository with the family name \p family (the style "Regular", the
    /// PostScript name the family without its spaces and "-Regular") and, with \p fsType >= 0, that fsType
    static QByteArray createFamilyFile(const QString& family, int fsType)
    {
        const QByteArray source = getRepositoryFontFile();
        QString postScriptName = family;
        postScriptName.remove(QLatin1Char(' '));
        postScriptName += QStringLiteral("-Regular");

        QByteArray file = TrueTypeTestFonts::withTable(source, "name", TrueTypeTestFonts::createNameTable(family, QStringLiteral("Regular"), postScriptName));
        if (fsType >= 0 && !file.isEmpty())
        {
            TrueTypeTestFonts::Tables tables;
            if (!TrueTypeTestFonts::readFontFile(file, &tables) || tables["OS/2"].size() < 10)
            {
                return QByteArray();
            }
            file = TrueTypeTestFonts::withTable(file, "OS/2", TrueTypeTestFonts::withU16(tables["OS/2"], 8, fsType));
        }
        return file;
    }

    /// Registers a font file as an application font, when the family is not registered yet (once per process and
    /// family); true, when a regular request of the family resolves to a font with a font file afterwards. Needs a
    /// QGuiApplication.
    static bool registerFile(const QString& family, const QByteArray& file)
    {
        if (!QFontDatabase::families().contains(family))
        {
            if (file.isEmpty() || QFontDatabase::addApplicationFontFromData(file) < 0)
            {
                return false;
            }
        }
        return QFontDatabase::families().contains(family) && isFontWithFile(family);
    }

    /// Registers a family made by createFamilyFile
    static bool registerFamily(const QString& family, int fsType)
    {
        return registerFile(family, QFontDatabase::families().contains(family) ? QByteArray() : createFamilyFile(family, fsType));
    }

    static bool registerEmbeddableFamily() { return registerFamily(getEmbeddableFamily(), -1); }
    static bool registerRestrictedFamily() { return registerFamily(getRestrictedFamily(), 0x0002); }
    static bool registerNoSubsettingFamily() { return registerFamily(getNoSubsettingFamily(), 0x0100); }

    /// The file of the variable family: createFamilyFile with an "fvar" table added
    static QByteArray createVariableFamilyFile()
    {
        return TrueTypeTestFonts::withTable(createFamilyFile(getVariableFamily(), -1), "fvar", TrueTypeTestFonts::createFvarTable());
    }

    static bool registerVariableFamily()
    {
        return registerFile(getVariableFamily(), QFontDatabase::families().contains(getVariableFamily()) ? QByteArray() : createVariableFamilyFile());
    }

    /// The same face with ONE glyph damaged: the composite glyph 131 ("Á") names the glyph numGlyphs (2620, which the
    /// font has not) as its first component. A reader of the face (readFaceInfo) accepts it - no table head changes -,
    /// a subset of the glyph 131 is refused (InvalidGlyph: a component index not below numGlyphs), a subset of any
    /// other glyph is not (no other glyph names the glyph 131: the row damagedFamily shows both). The system takes the
    /// file and draws the glyph 131 without the broken component or not at all; no row looks at that drawing.
    static QString getDamagedFamily() { return QStringLiteral("PDF4QT Test Damaged"); }

    /// The glyph the damaged family breaks, and its character
    static quint32 getDamagedGlyph() { return 131; }
    static QChar getDamagedCharacter() { return QChar(0x00C1); }

    /// The file of the damaged family: createFamilyFile with the u16 at the offset 12 of the glyph 131 in "glyf" (the
    /// glyphIndex of its first component record: numberOfContours and the box are 10 bytes, the flags 2) set to
    /// numGlyphs of "maxp"; empty, when the glyph 131 is not a composite glyph of at least 14 bytes
    static QByteArray createDamagedFamilyFile()
    {
        TrueTypeTestFonts::Tables tables;
        const QByteArray file = createFamilyFile(getDamagedFamily(), -1);
        if (!TrueTypeTestFonts::readFontFile(file, &tables))
        {
            return QByteArray();
        }

        const QByteArray& head = tables["head"];
        const QByteArray& loca = tables["loca"];
        const qsizetype glyph = qsizetype(getDamagedGlyph());
        const bool isLongLoca = TrueTypeTestFonts::readU16(head, 50) == 1;
        const qsizetype start = isLongLoca ? qsizetype(TrueTypeTestFonts::readU32(loca, 4 * glyph)) : 2 * qsizetype(TrueTypeTestFonts::readU16(loca, 2 * glyph));
        const qsizetype end = isLongLoca ? qsizetype(TrueTypeTestFonts::readU32(loca, 4 * glyph + 4)) : 2 * qsizetype(TrueTypeTestFonts::readU16(loca, 2 * glyph + 2));
        const QByteArray& glyf = tables["glyf"];
        if (end - start < 14 || end > glyf.size() || TrueTypeTestFonts::readI16(glyf, start) != -1)
        {
            return QByteArray();
        }

        const int numGlyphs = TrueTypeTestFonts::readU16(tables["maxp"], 4);
        return TrueTypeTestFonts::withTable(file, "glyf", TrueTypeTestFonts::withU16(glyf, start + 12, numGlyphs));
    }

    static bool registerDamagedFamily()
    {
        return registerFile(getDamagedFamily(), QFontDatabase::families().contains(getDamagedFamily()) ? QByteArray() : createDamagedFamilyFile());
    }

    /// A family built by TrueTypeTestFonts without the letter "H" (the probe of the geometry rule of the synthesized
    /// style is then the first glyph with an outline - contract 2 of pdfcontentfontembedding.h). 1000 units per em,
    /// "cmap" U+0041 "A" -> the glyph 1 and nothing else:
    ///   glyph 0  .notdef  the rectangle [50 0 450 700]                                   advance 500
    ///   glyph 1  arch     one contour: (100, 0) on the curve, (300, 900) OFF the curve, (500, 0) on the curve - a
    ///                     quadratic arch, whose highest point is 0.25 x 0 + 0.5 x 900 + 0.25 x 0 = 450 at (300, 450)
    ///                                                                                    advance 600
    /// The header box of the glyph 1: with \p isTightHeader false the box of its points [100 0 500 900] (as the builder
    /// writes every simple glyph); with true the box of its outline [100 0 500 450] (the yMax at the offset 8 of the
    /// glyph changed to 450 - the convention of a tool, which writes the box of the curve). A raw font converts the
    /// quadratic segment to a cubic one with the control points at two thirds towards the off-curve point: (233.3, 600)
    /// and (366.7, 600) - its box of the control points reaches 600, the box of the curve 450.
    static QString getNoLetterHFamily(bool isTightHeader) { return isTightHeader ? QStringLiteral("PDF4QT Test No H Tight") : QStringLiteral("PDF4QT Test No H"); }

    static QByteArray createNoLetterHFamilyFile(bool isTightHeader)
    {
        using Fonts = TrueTypeTestFonts;
        Fonts::Description description;
        description.glyphs.push_back(Fonts::createRectangleGlyph(50, 0, 450, 700, 500));
        Fonts::Glyph arch;
        arch.contours.push_back({ Fonts::Point{ 100, 0, true }, Fonts::Point{ 300, 900, false }, Fonts::Point{ 500, 0, true } });
        arch.advance = 600;
        arch.leftSideBearing = 100;
        description.glyphs.push_back(arch);

        Fonts::Tables tables = Fonts::createTables(description);
        if (isTightHeader)
        {
            // The glyph 1 begins at the offset loca[1] x 2 ("loca" of 16-bit values); yMax at 8 of the glyph
            const qsizetype start = 2 * qsizetype(Fonts::readU16(tables["loca"], 2));
            tables["glyf"] = Fonts::withU16(tables["glyf"], start + 8, 450);
        }

        const QString family = getNoLetterHFamily(isTightHeader);
        QString postScriptName = family;
        postScriptName.remove(QLatin1Char(' '));
        tables["cmap"] = Fonts::createCmapTable({ { 0x0041, 1 } });
        tables["name"] = Fonts::createNameTable(family, QStringLiteral("Regular"), postScriptName + QStringLiteral("-Regular"));
        tables["post"] = Fonts::createPostTable(0, false);

        // "OS/2" of a regular face (weight 400, fsSelection REGULAR) with the vertical metrics of the description and
        // the ranges Basic Latin / Latin 1, so that every platform lists the family
        QByteArray os2 = Fonts::createOs2Table(400, 0, 0x0040, 0x0805, 700);
        os2 = Fonts::withU32(os2, 42, 1);
        os2 = Fonts::withU16(os2, 64, 0x0041);
        os2 = Fonts::withU16(os2, 66, 0x0041);
        os2 = Fonts::withU16(os2, 68, 800);
        os2 = Fonts::withU16(os2, 70, -200);
        os2 = Fonts::withU16(os2, 74, 900);
        os2 = Fonts::withU16(os2, 76, 200);
        os2 = Fonts::withU32(os2, 78, 1);
        tables["OS/2"] = os2;
        return Fonts::createFontFile(tables);
    }

    static bool registerNoLetterHFamily(bool isTightHeader)
    {
        const QString family = getNoLetterHFamily(isTightHeader);
        return registerFile(family, QFontDatabase::families().contains(family) ? QByteArray() : createNoLetterHFamilyFile(isTightHeader));
    }

    /// The raw font of a request of a family, made as PDFContentFontProvider makes the substitute of a request with
    /// a family (pdfcontentfonts.cpp: QFont(family), setBold, setItalic, the pixel size 1000)
    static QRawFont getRawFont(const QString& family, bool isBold, bool isItalic)
    {
        QFont font(family);
        font.setBold(isBold);
        font.setItalic(isItalic);
        font.setPixelSize(1000);
        return QRawFont::fromFont(font);
    }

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
