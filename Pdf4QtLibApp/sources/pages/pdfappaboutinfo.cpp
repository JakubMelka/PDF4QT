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

#include "pdfappaboutinfo.h"
#include "pdfappcontext.h"
#include "pdfappocrengine.h"
#include "pdfappworkspace.h"
#include "pdfupdatechecker.h"
#include "pdfwhatsnew.h"

#include "pdfocrconfiguration.h"
#include "pdfocrmodelmanager.h"

#include "config.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStringDecoder>
#include <QSysInfo>
#include <QtEndian>

namespace pdf
{

/// Helpers of the information of About
class PDFAppAboutInfoHelper
{
public:
    PDFAppAboutInfoHelper() = delete;

    /// Resource of the bundled font Inter (Pdf4QtLibFluent/resources/fluent.qrc)
    static constexpr const char* INTER_RESOURCE = ":/pdf4qtfluent/fonts/Inter-Regular.ttf";

    /// Resource of the bundled monospaced font JetBrains Mono (owner decision Q5 of step 7)
    static constexpr const char* JETBRAINS_MONO_RESOURCE = ":/pdf4qtfluent/fonts/JetBrainsMono-Regular.ttf";

    /// Resource of one of the Liberation Fonts (Pdf4QtLibCore/fonts.qrc)
    static constexpr const char* LIBERATION_RESOURCE = ":/fonts/liberation-fonts-ttf/LiberationSans-Regular.ttf";

    /// Licenses of the bundled fonts, a part of the same resources
    static constexpr const char* INTER_LICENSE_RESOURCE = ":/pdf4qtfluent/fonts/Inter-LICENSE.txt";
    static constexpr const char* JETBRAINS_MONO_LICENSE_RESOURCE = ":/pdf4qtfluent/fonts/JetBrainsMono-LICENSE.txt";

    /// Length of the version of the language models: the first digits of the commit, from which they come
    static constexpr int COMMIT_LENGTH = 10;

    /// Version of a font of the resources from its name table (empty, when it cannot be read)
    static QString readResourceFontVersion(const char* resource)
    {
        QFile fontFile(QString::fromLatin1(resource));
        QByteArray fontData;
        if (fontFile.open(QFile::ReadOnly))
        {
            fontData = fontFile.readAll();
        }
        return PDFAppAboutInfo::getFontVersion(fontData);
    }

    /// Longest version text taken from a font
    static constexpr int MAXIMUM_FONT_VERSION_LENGTH = 32;

    static quint16 readUInt16(const QByteArray& data, qsizetype offset, bool* ok)
    {
        if (offset < 0 || offset + 2 > data.size())
        {
            *ok = false;
            return 0;
        }
        return qFromBigEndian<quint16>(data.constData() + offset);
    }

    static quint32 readUInt32(const QByteArray& data, qsizetype offset, bool* ok)
    {
        if (offset < 0 || offset + 4 > data.size())
        {
            *ok = false;
            return 0;
        }
        return qFromBigEndian<quint32>(data.constData() + offset);
    }

    /// Text of a record of the name table: platforms 0 and 3 are UTF-16BE, platform 1 is Latin-1
    static QString decodeName(const QByteArray& data, qsizetype offset, qsizetype length, quint16 platform)
    {
        if (offset < 0 || length <= 0 || offset + length > data.size())
        {
            return QString();
        }

        if (platform == 1)
        {
            return QString::fromLatin1(data.constData() + offset, length);
        }

        QString text;
        for (qsizetype i = 0; i + 1 < length; i += 2)
        {
            const char16_t code = char16_t((quint8(data[offset + i]) << 8) | quint8(data[offset + i + 1]));
            text += QChar(code);
        }
        return text;
    }

    /// "Version 4.001;git-..." -> "4.001" (digits and dots only)
    static QString extractVersion(const QString& text)
    {
        QString value = text.trimmed();
        if (value.startsWith(QLatin1String("Version"), Qt::CaseInsensitive))
        {
            value = value.mid(7).trimmed();
        }

        QString version;
        for (const QChar character : value)
        {
            if (!(character.isDigit() || character == QLatin1Char('.')) || version.size() >= MAXIMUM_FONT_VERSION_LENGTH)
            {
                break;
            }
            version += character;
        }
        return version;
    }
};

QString PDFAppAboutInfo::getVersion()
{
    return PDFAppFooter::getDisplayVersion();
}

QString PDFAppAboutInfo::getReleaseText(const PDFWhatsNewCatalog& catalog, const QVersionNumber& version)
{
    const PDFWhatsNewRelease* release = version.isNull() ? nullptr : catalog.findRelease(version);
    if (!release)
    {
        return QString();
    }
    if (release->isUnreleased || !release->date.isValid())
    {
        return tr("Not released yet");
    }
    return tr("Released %1").arg(PDFUpdateStatus::formatDate(release->date));
}

QString PDFAppAboutInfo::getHeroVersionText(const PDFWhatsNewCatalog& catalog, const QVersionNumber& version)
{
    const QString versionText = tr("Version %1").arg(version.isNull() ? getVersion() : PDFWhatsNewRelease::getDisplayVersion(version));
    const QString releaseText = getReleaseText(catalog, version);
    return releaseText.isEmpty() ? versionText : tr("%1 · %2").arg(versionText, releaseText);
}

QString PDFAppAboutInfo::getHeroVersionText()
{
    return getHeroVersionText(*PDFWhatsNewCatalog::getBuiltin(), PDFWhatsNewCatalog::getRunningVersion());
}

QString PDFAppAboutInfo::getBuildType()
{
#if defined(NDEBUG)
    return tr("Release");
#else
    return tr("Debug");
#endif
}

QString PDFAppAboutInfo::getVersionText()
{
    return tr("%1 (%2)").arg(getVersion(), getBuildType());
}

QString PDFAppAboutInfo::getBuildDate()
{
#if defined(PDF4QT_BUILD_DATE)
    return QString::fromUtf8(PDF4QT_BUILD_DATE).left(64);
#else
    return QString();
#endif
}

QString PDFAppAboutInfo::getCommit()
{
#if defined(PDF4QT_BUILD_COMMIT)
    return QString::fromUtf8(PDF4QT_BUILD_COMMIT).left(64);
#else
    return QString();
#endif
}

QString PDFAppAboutInfo::getCompiler()
{
#if defined(__clang__)
    return QStringLiteral("Clang %1.%2.%3").arg(__clang_major__).arg(__clang_minor__).arg(__clang_patchlevel__);
#elif defined(_MSC_VER)
    return QStringLiteral("MSVC %1.%2").arg(_MSC_VER / 100).arg(_MSC_VER % 100, 2, 10, QLatin1Char('0'));
#elif defined(__GNUC__)
    return QStringLiteral("GCC %1.%2.%3").arg(__GNUC__).arg(__GNUC_MINOR__).arg(__GNUC_PATCHLEVEL__);
#else
    return tr("Unknown compiler");
#endif
}

QString PDFAppAboutInfo::getCompilerText()
{
    return tr("%1, %2").arg(getCompiler(), QSysInfo::buildCpuArchitecture());
}

QString PDFAppAboutInfo::getQtVersionText(const QString& runTimeVersion, const QString& buildTimeVersion)
{
    if (runTimeVersion == buildTimeVersion || buildTimeVersion.isEmpty())
    {
        return runTimeVersion;
    }
    return tr("%1 (built with %2)").arg(runTimeVersion, buildTimeVersion);
}

QString PDFAppAboutInfo::getQtVersionText()
{
    return getQtVersionText(QString::fromLatin1(qVersion()), QStringLiteral(QT_VERSION_STR));
}

QString PDFAppAboutInfo::getPlatform()
{
    return QSysInfo::prettyProductName();
}

QString PDFAppAboutInfo::getSettingsText(const PDFDatabaseState& state)
{
    switch (state.mode)
    {
        case PDFDatabaseStorageMode::Disk:
            return QDir::toNativeSeparators(state.filePath);

        case PDFDatabaseStorageMode::Portable:
            return tr("Not saved (portable mode)");

        case PDFDatabaseStorageMode::ReadOnlyNewerSchema:
            return tr("%1 (read only)").arg(QDir::toNativeSeparators(state.filePath));

        case PDFDatabaseStorageMode::MemoryFallback:
            return tr("Not saved (%1 cannot be opened)").arg(QDir::toNativeSeparators(state.filePath));
    }

    return QString();
}

QString PDFAppAboutInfo::getLogText(const QString& logDirectory, bool isPortable)
{
    if (isPortable)
    {
        return tr("None (portable mode)");
    }
    if (logDirectory.isEmpty())
    {
        return tr("None");
    }
    return QDir::toNativeSeparators(logDirectory);
}

QList<PDFAppBuildInfoRow> PDFAppAboutInfo::getBuildRows(const PDFAppContext* context)
{
    QList<PDFAppBuildInfoRow> rows;
    rows.append({ tr("Version"), getVersionText() });

    const QString buildDate = getBuildDate();
    if (!buildDate.isEmpty())
    {
        rows.append({ tr("Build date"), buildDate });
    }

    const QString commit = getCommit();
    if (!commit.isEmpty())
    {
        rows.append({ tr("Commit"), commit });
    }

    rows.append({ tr("Compiler"), getCompilerText() });
    rows.append({ tr("Qt"), getQtVersionText() });
    rows.append({ tr("Platform"), getPlatform() });

    PDFDatabaseState state;
    bool isPortable = true;
    QString logDirectory;
    if (context)
    {
        state = context->getStorageState();
        isPortable = context->isPortable();
        // Only the folder of an installed log (no folder, when no log is written)
        logDirectory = context->getLogDirectory();
    }
    else
    {
        state.mode = PDFDatabaseStorageMode::Portable;
    }

    rows.append({ tr("Settings"), getSettingsText(state) });
    rows.append({ tr("Log folder"), getLogText(logDirectory, isPortable), !isPortable && !logDirectory.isEmpty() });
    return rows;
}

QString PDFAppAboutInfo::toText(const QList<PDFAppBuildInfoRow>& rows)
{
    QStringList lines;
    lines << QStringLiteral("PDF4QT");
    for (const PDFAppBuildInfoRow& row : rows)
    {
        lines << QStringLiteral("%1: %2").arg(row.key, row.value);
    }
    return lines.join(QLatin1Char('\n'));
}

std::vector<PDFAppThirdPartyLibrary> PDFAppAboutInfo::getLibraries()
{
    std::vector<PDFAppThirdPartyLibrary> libraries = getLinkedLibraries();

    // The fonts of the user interface are a part of Pdf4QtLibFluent
    PDFAppThirdPartyLibrary inter;
    inter.name = QStringLiteral("Inter");
    inter.version = PDFAppAboutInfoHelper::readResourceFontVersion(PDFAppAboutInfoHelper::INTER_RESOURCE);
    inter.purpose = tr("Font of the user interface");
    inter.license = QStringLiteral("OFL-1.1");
    inter.homepage = QUrl(QStringLiteral("https://rsms.me/inter/"));
    inter.licenseFile = QString::fromLatin1(PDFAppAboutInfoHelper::INTER_LICENSE_RESOURCE);
    libraries.push_back(inter);

    PDFAppThirdPartyLibrary jetBrainsMono;
    jetBrainsMono.name = QStringLiteral("JetBrains Mono");
    jetBrainsMono.version = PDFAppAboutInfoHelper::readResourceFontVersion(PDFAppAboutInfoHelper::JETBRAINS_MONO_RESOURCE);
    jetBrainsMono.purpose = tr("Monospaced font of addresses, commands and code");
    jetBrainsMono.license = QStringLiteral("OFL-1.1");
    jetBrainsMono.homepage = QUrl(QStringLiteral("https://github.com/JetBrains/JetBrainsMono"));
    jetBrainsMono.licenseFile = QString::fromLatin1(PDFAppAboutInfoHelper::JETBRAINS_MONO_LICENSE_RESOURCE);
    libraries.push_back(jetBrainsMono);

    // The metrics of the 14 standard fonts of PDF are data of Pdf4QtLibCore (afm.qrc, with their license file;
    // Pdf4QtLibCore/afm/README.txt). The files have no common version (each one has the version of its font):
    // the table shows a dash. The address is the origin of the archive.
    PDFAppThirdPartyLibrary standardFontMetrics;
    standardFontMetrics.name = QStringLiteral("Adobe Core 14 AFM font metrics");
    standardFontMetrics.purpose = tr("Glyph widths of the 14 standard fonts of PDF");
    standardFontMetrics.license = QStringLiteral("APAFML");
    standardFontMetrics.homepage = QUrl(QStringLiteral("https://download.macromedia.com/pub/developer/opentype/tech-notes/Core14_AFMs.zip"));
    standardFontMetrics.licenseFile = QDir(getLicenseDirectory()).filePath(QStringLiteral("Adobe_Core14_AFM_license.txt"));
    libraries.push_back(standardFontMetrics);

    // The fonts for documents without embedded fonts and the character maps of PDF, resources of Pdf4QtLibCore
    PDFAppThirdPartyLibrary liberationFonts;
    liberationFonts.name = QStringLiteral("Liberation Fonts");
    liberationFonts.version = PDFAppAboutInfoHelper::readResourceFontVersion(PDFAppAboutInfoHelper::LIBERATION_RESOURCE);
    liberationFonts.purpose = tr("Substitutes of the standard fonts of PDF");
    liberationFonts.license = QStringLiteral("OFL-1.1");
    liberationFonts.homepage = QUrl(QStringLiteral("https://github.com/liberationfonts/liberation-fonts"));
    liberationFonts.licenseFile = QDir(getLicenseDirectory()).filePath(QStringLiteral("Liberation_Fonts_LICENSE.txt"));
    libraries.push_back(liberationFonts);

    PDFAppThirdPartyLibrary characterMaps;
    characterMaps.name = QStringLiteral("Adobe CMap Resources");
    characterMaps.purpose = tr("Character maps of Asian fonts");
    characterMaps.license = QStringLiteral("BSD-3-Clause");
    characterMaps.homepage = QUrl(QStringLiteral("https://github.com/adobe-type-tools/cmap-resources"));
    characterMaps.licenseFile = QDir(getLicenseDirectory()).filePath(QStringLiteral("Adobe_CMap_LICENSE.txt"));
    libraries.push_back(characterMaps);

    // The table of pdfnametounicode.cpp in Pdf4QtLibCore
    PDFAppThirdPartyLibrary glyphList;
    glyphList.name = QStringLiteral("Adobe Glyph List");
    glyphList.version = QStringLiteral("2.0");
    glyphList.purpose = tr("Characters of the glyph names of fonts");
    glyphList.license = QStringLiteral("BSD-3-Clause");
    glyphList.homepage = QUrl(QStringLiteral("https://github.com/adobe-type-tools/agl-aglfn"));
    glyphList.licenseFile = QDir(getLicenseDirectory()).filePath(QStringLiteral("Adobe_Glyph_List_LICENSE.txt"));
    libraries.push_back(glyphList);

    // Many icons of Pdf4QtLibFluent come from these sets, SOURCES.md next to the icons has the origin of each one
    // (the text of Lucide has the license of Feather too)
    PDFAppThirdPartyLibrary icons;
    icons.name = QStringLiteral("Lucide and Feather");
    icons.purpose = tr("Icons");
    icons.license = QStringLiteral("ISC, MIT");
    icons.homepage = QUrl(QStringLiteral("https://lucide.dev/"));
    icons.licenseFile = QDir(getLicenseDirectory()).filePath(QStringLiteral("Lucide_LICENSE.txt"));
    libraries.push_back(icons);

    PDFAppThirdPartyLibrary tablerIcons;
    tablerIcons.name = QStringLiteral("Tabler Icons");
    tablerIcons.purpose = tr("Icons");
    tablerIcons.license = QStringLiteral("MIT");
    tablerIcons.homepage = QUrl(QStringLiteral("https://tabler.io/icons"));
    tablerIcons.licenseFile = QDir(getLicenseDirectory()).filePath(QStringLiteral("Tabler_LICENSE.txt"));
    libraries.push_back(tablerIcons);

#if defined(Q_OS_LINUX)
    // Qt for Linux loads ICU (the AppImage carries it); on Windows it is a part of the system
    PDFAppThirdPartyLibrary unicode;
    unicode.name = QStringLiteral("ICU");
    unicode.purpose = tr("Unicode texts of Qt");
    unicode.license = QStringLiteral("ICU");
    unicode.homepage = QUrl(QStringLiteral("https://icu.unicode.org/"));
    unicode.licenseFile = QDir(getLicenseDirectory()).filePath(QStringLiteral("ICU_LICENSE.txt"));
    libraries.push_back(unicode);
#endif

    if (PDFAppOcrEngine::isBuiltIn())
    {
        // The license texts are installed with the data of the text recognition
        const QString ocrDirectory = PDFOCRModelManager::getDefaultBuiltInDirectory();
        const QDir licenseDirectory(QDir(ocrDirectory).filePath(QStringLiteral("licenses")));

        PDFAppThirdPartyLibrary tesseract;
        tesseract.name = QStringLiteral("Tesseract OCR");
        tesseract.version = PDFAppOcrEngine::getTesseractVersion();
        tesseract.purpose = tr("Text recognition");
        tesseract.license = QStringLiteral("Apache-2.0");
        tesseract.homepage = QUrl(QStringLiteral("https://github.com/tesseract-ocr/tesseract"));
        tesseract.licenseFile = licenseDirectory.filePath(QStringLiteral("Tesseract_LICENSE.txt"));
        libraries.push_back(tesseract);

        PDFAppThirdPartyLibrary leptonica;
        leptonica.name = QStringLiteral("Leptonica");
        leptonica.version = PDFAppOcrEngine::getLeptonicaVersion();
        leptonica.purpose = tr("Image processing of the text recognition");
        leptonica.license = QStringLiteral("BSD-2-Clause");
        leptonica.homepage = QUrl(QStringLiteral("https://github.com/DanBloomberg/leptonica"));
        leptonica.licenseFile = licenseDirectory.filePath(QStringLiteral("Leptonica_license.txt"));
        libraries.push_back(leptonica);

        // The libraries, which Tesseract and Leptonica load; the application does not know their versions
        struct EngineLibrary
        {
            const char* name;
            const char* license;
            const char* homepage;
            const char* licenseFile;
        };
        constexpr EngineLibrary ENGINE_LIBRARIES[] = {
            { "curl", "curl", "https://curl.se/", "curl_COPYING.txt" },
            { "GIFLIB", "MIT", "https://giflib.sourceforge.net/", "giflib_COPYING.txt" },
            { "libarchive", "BSD-2-Clause", "https://www.libarchive.org/", "libarchive_COPYING.txt" },
            { "liblzma", "0BSD", "https://tukaani.org/xz/", "liblzma_COPYING.txt" },
            { "LibTIFF", "libtiff", "https://libtiff.gitlab.io/libtiff/", "libtiff_LICENSE.txt" },
            { "libwebp", "BSD-3-Clause", "https://chromium.googlesource.com/webm/libwebp", "libwebp_COPYING.txt" },
            { "LZ4", "BSD-2-Clause", "https://lz4.org/", "lz4_LICENSE.txt" },
            { "Zstandard", "BSD-3-Clause", "https://facebook.github.io/zstd/", "zstd_LICENSE.txt" }
        };
        for (const EngineLibrary& engineLibrary : ENGINE_LIBRARIES)
        {
            PDFAppThirdPartyLibrary library;
            library.name = QString::fromLatin1(engineLibrary.name);
            library.purpose = tr("Library used by the text recognition");
            library.license = QString::fromLatin1(engineLibrary.license);
            library.homepage = QUrl(QString::fromLatin1(engineLibrary.homepage));
            library.licenseFile = QDir(getLicenseDirectory()).filePath(QString::fromLatin1(engineLibrary.licenseFile));
            libraries.push_back(library);
        }

        for (const PDFAppThirdPartyLibrary& models : getLanguageModels(ocrDirectory))
        {
            libraries.push_back(models);
        }
    }
    return libraries;
}

std::vector<PDFAppThirdPartyLibrary> PDFAppAboutInfo::getLanguageModels(const QString& ocrDirectory)
{
    std::vector<PDFAppThirdPartyLibrary> libraries;
    for (const PDFOCRModelProfile profile : PDFOCRConfiguration::getProfiles())
    {
        const QDir profileDirectory(QDir(ocrDirectory).filePath(QStringLiteral("tesseract/") + PDFOCRConfiguration::getProfileIdentifier(profile)));
        QFile file(profileDirectory.filePath(QStringLiteral("manifest.json")));
        if (!file.open(QFile::ReadOnly) || file.size() > MAXIMUM_MANIFEST_SIZE)
        {
            continue;
        }

        const QJsonObject manifest = QJsonDocument::fromJson(file.read(MAXIMUM_MANIFEST_SIZE)).object();
        const QJsonArray models = manifest.value(QStringLiteral("models")).toArray();
        if (models.isEmpty())
        {
            continue;
        }

        PDFAppThirdPartyLibrary library;
        library.name = tr("Tesseract models (%1)").arg(PDFOCRConfiguration::getProfileName(profile));
        const int count = int(models.size());
        library.purpose = count == 1 ? tr("%Ln built-in language of the text recognition", nullptr, count) : tr("%Ln built-in languages of the text recognition", nullptr, count);
        library.license = manifest.value(QStringLiteral("license")).toString(QStringLiteral("Apache-2.0"));

        // The models of a set come from one commit of one repository
        const QJsonObject model = models.first().toObject();
        library.version = model.value(QStringLiteral("version")).toString().left(PDFAppAboutInfoHelper::COMMIT_LENGTH);
        library.homepage = QUrl(model.value(QStringLiteral("source")).toString(), QUrl::StrictMode);
        if (library.homepage.scheme() != QLatin1String("https"))
        {
            library.homepage = QUrl(QStringLiteral("https://github.com/tesseract-ocr"));
        }

        // The license of the models is not the license of the engine; only a file beside the manifest
        const QString licenseFile = QFileInfo(manifest.value(QStringLiteral("licenseFile")).toString()).fileName();
        library.licenseFile = licenseFile.isEmpty() ? QDir(ocrDirectory).filePath(QStringLiteral("licenses/tessdata_LICENSE.txt")) : profileDirectory.filePath(licenseFile);
        libraries.push_back(library);
    }
    return libraries;
}

QString PDFAppAboutInfo::getLicenseDirectory()
{
    return QDir::cleanPath(QDir(QCoreApplication::applicationDirPath()).absoluteFilePath(QStringLiteral(PDF4QT_LICENSES_RELATIVE_PATH)));
}

QString PDFAppAboutInfo::readLicense(const PDFAppThirdPartyLibrary& library, QString* error)
{
    if (library.licenseFile.isEmpty())
    {
        *error = tr("The text of this license is not a part of the installation.");
        return QString();
    }

    const QString filePath = QDir::toNativeSeparators(library.licenseFile);
    const QFileInfo fileInfo(library.licenseFile);
    if (!fileInfo.isFile())
    {
        *error = tr("The text of this license is missing in the installation: %1").arg(filePath);
        return QString();
    }

    QFile file(library.licenseFile);
    if (fileInfo.size() > MAXIMUM_LICENSE_SIZE || !file.open(QFile::ReadOnly))
    {
        *error = tr("The text of this license cannot be read: %1").arg(filePath);
        return QString();
    }

    const QByteArray data = file.read(MAXIMUM_LICENSE_SIZE);
    QStringDecoder decoder(QStringDecoder::Utf8);
    QString text = decoder(data);
    if (decoder.hasError())
    {
        text = QString::fromLatin1(data);
    }
    if (text.trimmed().isEmpty())
    {
        *error = tr("The text of this license cannot be read: %1").arg(filePath);
        return QString();
    }
    return text;
}

QString PDFAppAboutInfo::getFontVersion(const QByteArray& fontData)
{
    using Helper = PDFAppAboutInfoHelper;

    // Offset table: version, numTables, ... and the records of the tables (16 bytes)
    bool ok = true;
    const quint16 tableCount = Helper::readUInt16(fontData, 4, &ok);
    if (!ok)
    {
        return QString();
    }

    for (quint16 i = 0; i < tableCount; ++i)
    {
        const qsizetype recordOffset = 12 + qsizetype(i) * 16;
        const quint32 tag = Helper::readUInt32(fontData, recordOffset, &ok);
        const quint32 tableOffset = Helper::readUInt32(fontData, recordOffset + 8, &ok);
        if (!ok)
        {
            return QString();
        }

        if (tag != 0x6E616D65) // 'name'
        {
            continue;
        }

        const quint16 nameCount = Helper::readUInt16(fontData, qsizetype(tableOffset) + 2, &ok);
        const quint16 stringOffset = Helper::readUInt16(fontData, qsizetype(tableOffset) + 4, &ok);
        if (!ok)
        {
            return QString();
        }

        for (quint16 j = 0; j < nameCount; ++j)
        {
            const qsizetype nameOffset = qsizetype(tableOffset) + 6 + qsizetype(j) * 12;
            const quint16 platform = Helper::readUInt16(fontData, nameOffset, &ok);
            const quint16 nameId = Helper::readUInt16(fontData, nameOffset + 6, &ok);
            const quint16 length = Helper::readUInt16(fontData, nameOffset + 8, &ok);
            const quint16 offset = Helper::readUInt16(fontData, nameOffset + 10, &ok);
            if (!ok)
            {
                return QString();
            }

            if (nameId == 5 && (platform == 0 || platform == 1 || platform == 3))
            {
                const QString text = Helper::decodeName(fontData, qsizetype(tableOffset) + stringOffset + offset, length, platform);
                const QString version = Helper::extractVersion(text);
                if (!version.isEmpty())
                {
                    return version;
                }
            }
        }
        return QString();
    }

    return QString();
}

}   // namespace pdf
