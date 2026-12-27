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

#ifndef PDFAPPPATHS_H
#define PDFAPPPATHS_H

#include "pdfappglobal.h"
#include "pdfappcommandline.h"

#include <QString>

#include <optional>

namespace pdf
{

/// Locations of the data of the application. The organization and the application
/// name of QCoreApplication must be set before (main: "MelkaJ", "PDF4QT").
class PDF4QTLIBAPPSHARED_EXPORT PDFAppPaths
{
public:
    PDFAppPaths() = delete;

    /// Local (not roaming) data folder of the user: AppLocalDataLocation.
    /// The environment variable PDF4QT_APP_DATA_DIRECTORY
    /// replaces it (tests, a second profile), so does the option --config.
    static QString getDataDirectory();

    /// Sets the folder of all data of the application (--config; main, once at the start,
    /// before the first use of a path and before any thread). It writes the environment
    /// variable PDF4QT_APP_DATA_DIRECTORY, so the option wins over the variable and every
    /// process started from the application (a file opened by the system in PDF4QT) keeps
    /// the folder. The folder is created, when it does not exist, and a file is written
    /// into it and removed. The portable mode writes nothing: the folder is neither created
    /// nor tested, only its certificates are read.
    /// \returns the error, nothing is set then (std::nullopt = the folder is set)
    static std::optional<PDFAppCommandLineError> setDataDirectory(const QString& directory, bool isPortable);

    /// Identity of the folder of the data for the name, by which the instances find each
    /// other: empty for the normal folder of the user (also when it is given explicitly).
    /// The same folder written in another way (a link, "..", a trailing separator, an
    /// 8.3 name and the case of letters on Windows) has the same identity, also before
    /// the folder exists.
    static QString getDataDirectoryIdentity();

    /// File of the database of the schema version of the application:
    /// <data>/pdf4qt-<schema>.db (owner decision O19, PDFDatabaseFiles). The
    /// storage is opened with the folder (PDFDatabaseOptions::directory), so an
    /// older file is upgraded into it.
    static QString getDatabaseFilePath();

    /// Folder of the logs: Linux (and other Unix systems except macOS) the state
    /// directory of XDG (StateLocation/logs, ~/.local/state/...), elsewhere
    /// <data>/logs. With PDF4QT_APP_DATA_DIRECTORY it is <data>/logs (the normal folder
    /// of the user given explicitly is the profile of the user, not another one).
    static QString getLogDirectory();

    /// Folder of the digital IDs (.pfx) of the application: empty = the folder of the
    /// user account, PDFCertificateManager::getCertificateDirectory (the roaming data of
    /// PDF4QT, also in the portable mode, which has no data folder). With
    /// PDF4QT_APP_DATA_DIRECTORY (a second profile, tests) it is <data>/certificates,
    /// so such a profile never writes into the certificates of the user. The normal folder
    /// given explicitly is the profile of the user with the certificates of the user.
    static QString getCertificateDirectory();

    /// Sets the certificate folders of the application (main, once at the start, before
    /// any window): getCertificateDirectory, when it is not empty, with the folders of the
    /// old Editor and Viewer as read-only sources (Q5.5); otherwise nothing is changed
    static void installCertificateDirectories();
};

}   // namespace pdf

#endif // PDFAPPPATHS_H
