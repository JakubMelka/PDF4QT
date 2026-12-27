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

#ifndef PDFAPPABOUTINFO_H
#define PDFAPPABOUTINFO_H

#include "pdfappglobal.h"
#include "pdfdatabase.h"

#include <QByteArray>
#include <QCoreApplication>
#include <QList>
#include <QString>
#include <QUrl>
#include <QVersionNumber>

#include <vector>

namespace pdf
{

class PDFAppContext;
class PDFWhatsNewCatalog;

/// Third-party library, which the application PDF4QT links (or bundles, as the
/// fonts Inter and JetBrains Mono), as the table Third-party libraries of About (110:2158) shows it
class PDF4QTLIBAPPSHARED_EXPORT PDFAppThirdPartyLibrary
{
public:
    /// Name of the library ("FreeType")
    QString name;

    /// Version of the headers the application was built with (empty = the
    /// library has no version in its headers, the table shows a dash)
    QString version;

    /// Translated purpose of the library in PDF4QT
    QString purpose;

    /// License (SPDX like short name, as the copyright file of the library says)
    QString license;

    /// All licenses of a library, which has more of them (the tooltip of the license)
    QString licenseDetails;

    /// Home page of the library (https)
    QUrl homepage;

    /// File with the text of the license, which is a part of the installation (or of the
    /// resources of the application); empty = the installation has no text of it
    QString licenseFile;
};

/// Row of the build information (label and value)
class PDF4QTLIBAPPSHARED_EXPORT PDFAppBuildInfoRow
{
public:
    QString key;
    QString value;
    bool isFolder = false;  ///< The value is a folder (elided in the middle by its folders)
};

/// Information about the running build for the page About (Build information
/// 111:2368): only what is really known - the version of the project, the type
/// of the build, the compiler and the architecture of the build, Qt at build and
/// at run time, the system, the place of the settings database and of the logs.
/// The build date and the commit are shown only, when the build defines them
/// (PDF4QT_BUILD_DATE, PDF4QT_BUILD_COMMIT); nothing is invented.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppAboutInfo
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppAboutInfo)

public:
    PDFAppAboutInfo() = delete;

    /// Version as the user sees it (three parts, PDFAppFooter::getDisplayVersion)
    static QString getVersion();

    /// "Release" or "Debug" (NDEBUG of the build)
    static QString getBuildType();

    /// Value of the row Version ("1.6.0 (Release)")
    static QString getVersionText();

    /// Release of the version in the What's New catalog for the hero line of About
    /// (110:2163): "Released Mar 14, 2026" (the date as What's New shows it), "Not
    /// released yet" for a release with "date: unreleased", empty for a version,
    /// which has no release in the catalog (nothing is invented)
    static QString getReleaseText(const PDFWhatsNewCatalog& catalog, const QVersionNumber& version);

    /// Hero line of About: "Version 1.6.0 · Released Mar 14, 2026" (the release of
    /// the running version in the catalog of the application); the build date is a
    /// row of the build information
    static QString getHeroVersionText(const PDFWhatsNewCatalog& catalog, const QVersionNumber& version);
    static QString getHeroVersionText();

    /// Build date and commit of the build (empty, when the build does not define them)
    static QString getBuildDate();
    static QString getCommit();

    /// Compiler of the build ("MSVC 19.50", "GCC 15.1.0", "Clang 19.1.0")
    static QString getCompiler();

    /// Value of the row Compiler: the compiler and the architecture of the build
    static QString getCompilerText();

    /// Value of the row Qt: the version at run time, with the version of the build
    /// in parentheses, when they differ
    static QString getQtVersionText(const QString& runTimeVersion, const QString& buildTimeVersion);
    static QString getQtVersionText();

    /// Operating system (QSysInfo::prettyProductName)
    static QString getPlatform();

    /// Value of the row Settings: the file of the database, or the statement, that
    /// nothing is written (portable mode, memory fallback, read only copy)
    static QString getSettingsText(const PDFDatabaseState& state);

    /// Value of the row Log folder (portable mode: the logs go to stderr only;
    /// an empty folder: no log files)
    static QString getLogText(const QString& logDirectory, bool isPortable);

    /// All rows of the build information of the context (nullptr = no storage)
    static QList<PDFAppBuildInfoRow> getBuildRows(const PDFAppContext* context);

    /// Text copied by Copy build info ("Key: value" lines)
    static QString toText(const QList<PDFAppBuildInfoRow>& rows);

    /// Largest text of a license, which is read (the longest one has about 20 kB)
    static constexpr qint64 MAXIMUM_LICENSE_SIZE = 1024 * 1024;

    /// Largest manifest of a set of the language models, which is read
    static constexpr qint64 MAXIMUM_MANIFEST_SIZE = 4 * 1024 * 1024;

    /// Libraries of the table Third-party libraries in the order of the table; a build with
    /// the text recognition has also its engine and the built-in language models
    static std::vector<PDFAppThirdPartyLibrary> getLibraries();

    /// Sets of the language models in the folder of the built-in data of the text
    /// recognition, one entry for each manifest: the version and the license are those,
    /// which the manifest declares
    static std::vector<PDFAppThirdPartyLibrary> getLanguageModels(const QString& ocrDirectory);

    /// Folder of the license texts installed with every build
    static QString getLicenseDirectory();

    /// Reads the text of the license. \returns an empty text with the reason in \p error,
    /// when the installation has no text, or when it cannot be read.
    static QString readLicense(const PDFAppThirdPartyLibrary& library, QString* error);

    /// Version of a TrueType / OpenType font from its name table (name id 5,
    /// "Version 4.001;git..." gives "4.001"); empty for damaged data
    static QString getFontVersion(const QByteArray& fontData);

private:
    /// Versions from the headers of the libraries (pdfappthirdparty.cpp)
    static std::vector<PDFAppThirdPartyLibrary> getLinkedLibraries();
};

}   // namespace pdf

#endif // PDFAPPABOUTINFO_H
