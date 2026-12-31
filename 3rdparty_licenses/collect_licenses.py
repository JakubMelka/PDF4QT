# collect_licenses.py | 3rdparty_licenses/collect_licenses.py | rev 1.8.0
# MIT License
#
# Copyright (c) 2018-2026 Jakub Melka and Contributors
#
# Permission is hereby granted, free of charge, to any person obtaining a copy
# of this software and associated documentation files (the "Software"), to deal
# in the Software without restriction, including without limitation the rights
# to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
# copies of the Software, and to permit persons to whom the Software is
# furnished to do so, subject to the following conditions:
#
# The above copyright notice and this permission notice shall be included in all
# copies or substantial portions of the Software.
#
# THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
# IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
# FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
# AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
# LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
# OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
# SOFTWARE.

"""Collects the license texts of the third-party libraries, which PDF4QT distributes.

Usage: python collect_licenses.py --vcpkg <vcpkg_installed>/<triplet> --qt <sources of Qt>

Writes the texts to the folder of this script in their original wording: the copyright files of
the packages of vcpkg, the licenses of Qt (LGPL-3.0 and GPL-3.0, on which it builds) and the
notices of the third-party code inside of the libraries of Qt (its files qt_attribution.json).
Run it after an update of vcpkg.json or of Qt. A new library needs a line below, its file in the
list PDF4QT_LICENSE_FILES of the main CMakeLists.txt (which installs the texts) and a row in
Pdf4QtLibApp/sources/pages/pdfappthirdparty.cpp (which the dialog Third-party notices shows).
The other texts of the folder (Adobe, tessdata, FTL, the README of libjpeg, Lucide with Feather and
Tabler for the icons of Pdf4QtLibFluent, ICU of Qt for Linux and the bundled image-processing
license) are kept by hand.
"""

import argparse
import json
import pathlib
import sys

FOLDER = pathlib.Path(__file__).resolve().parent
REPOSITORY = FOLDER.parent

VCPKG_TEXTS = {
    'asmjit': 'AsmJit_LICENSE.txt',
    'blend2d': 'Blend2D_LICENSE.txt',
    'brotli': 'Brotli_LICENSE.txt',
    'bzip2': 'bzip2_LICENSE.txt',
    'clipper2': 'Clipper2_LICENSE.txt',
    'curl': 'curl_COPYING.txt',
    'giflib': 'giflib_COPYING.txt',
    'lcms': 'LittleCMS_COPYING.txt',
    'leptonica': 'Leptonica_license.txt',
    'libarchive': 'libarchive_COPYING.txt',
    'libjpeg-turbo': 'libjpeg-turbo_LICENSE.txt',
    'liblzma': 'liblzma_COPYING.txt',
    'libpng': 'libpng_LICENSE.txt',
    'libwebp': 'libwebp_COPYING.txt',
    'lz4': 'lz4_LICENSE.txt',
    'openjpeg': 'OpenJPEG_LICENSE.txt',
    'openssl': 'OpenSSL_license.txt',
    'sqlite3': 'SQLite_LICENSE.txt',
    'tbb': 'oneTBB_LICENSE.txt',
    'tesseract': 'Tesseract_LICENSE.txt',
    'tiff': 'libtiff_LICENSE.txt',
    'zlib': 'zlib_LICENSE.txt',
    'zstd': 'zstd_LICENSE.txt',
}

# Data compiled into Pdf4QtLibCore, their licenses are beside them
REPOSITORY_TEXTS = {
    'Pdf4QtLibCore/cmaps/LICENSE.txt': 'Adobe_CMap_LICENSE.txt',
    'Pdf4QtLibCore/liberation-fonts-ttf/LICENSE': 'Liberation_Fonts_LICENSE.txt',
}

# LGPL-3.0, section 4: the notice, that the library is used, and where its sources are
QT_NOTICE = """PDF4QT uses the libraries of Qt (https://www.qt.io/), Copyright (C) The Qt Company Ltd. and
other contributors, under the GNU Lesser General Public License version 3, which follows with the GNU
General Public License version 3, on which it builds.

The libraries are distributed unmodified, as separate files, which PDF4QT loads dynamically: they can be
replaced by a modified version compatible with them. The sources of all versions of Qt are at
https://download.qt.io/archive/qt/ (the version is in the dialog About of PDF4QT), the sources of PDF4QT
at https://github.com/JakubMelka/PDF4QT.
"""

# The distributed modules of Qt, and the modules (QDocModule), whose third-party code is not in them
QT_REPOSITORIES = ('qtbase', 'qtsvg', 'qtimageformats', 'qtmultimedia', 'qtspeech')
QT_LEFT_OUT_MODULES = ('qttestlib', 'qtsql', 'qtspatialaudio', 'qtcmake', 'qtopengl')
QT_LEFT_OUT_PATHS = ('android', 'gradle', 'wasm', 'cocoa', 'ffmpeg', 'testlib', 'testinternal', 'examples', 'tests', 'util')


def read_text(path):
    data = path.read_bytes()
    try:
        text = data.decode('utf-8-sig')
    except UnicodeDecodeError:
        text = data.decode('latin-1')
    return text.replace('\r\n', '\n').replace('\r', '\n')


def write_text(name, text):
    (FOLDER / name).write_bytes(text.replace('\n', '\r\n').encode('utf-8'))
    print(f'{name}: {len(text)} characters')


def as_list(value):
    if not value:
        return []
    return value if isinstance(value, list) else [value]


def get_qt_notices(qt):
    """The notices of the third-party code of Qt: the statement of each component and the texts of
    the licenses; a text used by more components is written once"""
    components = []
    texts = {}
    for repository in QT_REPOSITORIES:
        for path in sorted((qt / repository / 'src').rglob('qt_attribution.json')):
            if any(part in QT_LEFT_OUT_PATHS for part in path.relative_to(qt / repository).parts):
                continue
            for entry in as_list(json.loads(path.read_text(encoding='utf-8'), strict=False)):
                usage = entry.get('QtUsage', '')
                if entry.get('QDocModule') in QT_LEFT_OUT_MODULES or usage.startswith('Used as part of the build system'):
                    continue
                files = [path.parent / entry.get('Path', '.') / name if (path.parent / entry.get('Path', '.') / name).is_file() else path.parent / name
                         for name in as_list(entry.get('LicenseFile')) + as_list(entry.get('LicenseFiles'))]
                if not files:
                    identifiers = entry['LicenseId'].replace('(', ' ').replace(')', ' ').split()
                    files = [qt / repository / 'LICENSES' / f'{identifier}.txt' for identifier in identifiers if identifier not in ('AND', 'OR', 'WITH')]
                numbers = []
                for file in files:
                    if not file.is_file():
                        sys.exit(f'The license {file} of {entry["Name"]} was not found')
                    numbers.append(texts.setdefault(read_text(file), len(texts) + 1))
                lines = [f'{entry["Name"]} {entry.get("Version", "")}'.strip()]
                lines += as_list(entry.get('Copyright'))
                if 'CopyrightFile' in entry:
                    lines += read_text(path.parent / entry['CopyrightFile']).splitlines()
                lines.append(f'License: {entry.get("License", entry["LicenseId"])} (text {", ".join(str(number) for number in sorted(set(numbers)))})')
                lines.append(entry.get('Homepage', ''))
                components.append('\n'.join(line.strip() for line in lines if line.strip()))
    separator = '\n' + '-' * 80 + '\n'
    result = 'Third-party code in the libraries of Qt, which PDF4QT distributes\n\n' + '\n\n'.join(components) + '\n'
    for text, number in texts.items():
        result += f'{separator}Text {number}{separator}\n{text.strip(chr(10))}\n'
    return result


def main():
    parser = argparse.ArgumentParser(description='Collects the license texts of the distributed third-party libraries')
    parser.add_argument('--vcpkg', type=pathlib.Path, help='folder of the installed packages of vcpkg with the subfolder share')
    parser.add_argument('--qt', type=pathlib.Path, help='folder of the sources of Qt with the subfolder qtbase')
    arguments = parser.parse_args()

    for source, name in REPOSITORY_TEXTS.items():
        write_text(name, read_text(REPOSITORY / source))
    if arguments.vcpkg:
        for port, name in VCPKG_TEXTS.items():
            write_text(name, read_text(arguments.vcpkg / 'share' / port / 'copyright'))
    if arguments.qt:
        licenses = arguments.qt / 'qtbase' / 'LICENSES'
        write_text('Qt_LICENSE.txt', QT_NOTICE + '\n' + '-' * 80 + '\n\n' + read_text(licenses / 'LGPL-3.0-only.txt') + '\n' + '-' * 80 + '\n\n' + read_text(licenses / 'GPL-3.0-only.txt'))
        write_text('Qt_third_party_notices.txt', get_qt_notices(arguments.qt))
    return 0


if __name__ == '__main__':
    sys.exit(main())
