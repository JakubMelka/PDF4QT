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

"""Checks the packages of Windows.

Usage: python check_package.py <installed folder with PDF4QT.exe> [package.msi | .msix | .zip]...

The folder: every library, which a program, a library or a plugin loads, is there or in Windows; no
library is there, which nobody loads; the plugins of Qt, the data and the license texts, which are
found only at run time, are there; nothing is a debug build; each program has its one manifest.
Each package: it carries exactly the files of the folder (names and sizes), and the components of
the MSI are 64-bit. The manifest and the pictures of MSIX belong only to the MSIX package.
Ends with 1 and the list of the problems. Runs on Windows only (msi.dll), needs no installation.
"""

import ctypes
import os
import pathlib
import re
import struct
import sys
import urllib.parse
import zipfile

LICENSES = pathlib.Path(__file__).resolve().parent.parent / '3rdparty_licenses'

# Loaded or read at run time, so no import table names them
REQUIRED_FILES = (
    'PDF4QT.exe',
    'PdfTool.exe',
    # The old encryption of certificate files (.pfx), loaded by PDFPkcs12Reader from the folder of the program
    'legacy.dll',
    'iconengines/qsvgicon.dll',
    'imageformats/qjpeg.dll',
    'imageformats/qsvg.dll',
    'imageformats/qtiff.dll',
    'imageformats/qwebp.dll',
    'platforms/qwindows.dll',
    # Without a TLS backend of Qt every https request fails with "TLS initialization failed" (issue #436)
    'tls/qcertonlybackend.dll',
    'tls/qschannelbackend.dll',
    'texttospeech/qtexttospeech_sapi.dll',
    'texttospeech/qtexttospeech_winrt.dll',
    'ocr/tesseract/fast/manifest.json',
    'ocr/tesseract/fast/tessdata/eng.traineddata',
    'translations/PDF4QT_en.qm',
    'licenses/PDF4QT_LICENSE.txt',
)

# Not on Windows: PDF4QT uses oneTBB only with GCC, Qt takes ICU of the system
UNUSED_LICENSES = ('ICU_LICENSE.txt', 'oneTBB_LICENSE.txt')

# What the one manifest of a program must have (Pdf4QtApp/app.manifest, PdfTool/PdfTool.manifest)
MANIFEST_BASE = ('level="asInvoker"', '{8e0f7a12-bfb3-4fe8-b9a5-48fd50a15a9a}', 'longPathAware')
MANIFESTS = {
    'pdf4qt.exe': MANIFEST_BASE + ('Microsoft.Windows.Common-Controls', 'PerMonitorV2'),
    'pdftool.exe': MANIFEST_BASE,
}

# The runtime of MSVC is shipped whole and never taken from the system
MSVC_RUNTIME = re.compile(r'(concrt|msvcp|vccorlib|vcruntime)\d+(_\w+)?\.dll')
DEBUG_RUNTIME = re.compile(r'((concrt|msvcp|vccorlib|vcruntime)\d+(_\d)?d(_\w+)?|ucrtbased)\.dll')
MSIX_FILES = re.compile(r'appxmanifest\.xml|assets/.*')
MSIX_OWN_FILES = ('appxblockmap.xml', 'appxsignature.p7x', '[content_types].xml')


def get_folder_files(folder):
    """The files of the folder: the path in lower case with '/' -> (the path, the size)"""
    files = {}
    for path in sorted(folder.rglob('*')):
        if path.is_file():
            name = path.relative_to(folder).as_posix()
            files[name.lower()] = (name, path.stat().st_size)
    return files


def get_imports(path):
    """Names of the libraries in the import and delay import tables of a 64-bit PE file, in lower case"""
    data = path.read_bytes()
    header = struct.unpack_from('<I', data, 0x3C)[0]
    section_count, optional_size = struct.unpack_from('<H12xH', data, header + 6)
    optional = header + 24
    if data[header:header + 4] != b'PE\0\0' or struct.unpack_from('<H', data, optional)[0] != 0x20B:
        raise ValueError('not a 64-bit program or library')
    sections = [struct.unpack_from('<4I', data, optional + optional_size + 40 * i + 8) for i in range(section_count)]

    def get_offset(address):
        for virtual_size, virtual_address, raw_size, raw_offset in sections:
            if virtual_address <= address < virtual_address + max(virtual_size, raw_size):
                return address - virtual_address + raw_offset
        raise ValueError('damaged import table')

    names = set()
    # The data directories 1 (import, 20 bytes, the name at 12) and 13 (delay import, 32 bytes, the name at 4)
    for index, size, name_offset in ((1, 20, 12), (13, 32, 4)):
        address = struct.unpack_from('<I', data, optional + 112 + 8 * index)[0]
        position = get_offset(address) if address else 0
        while address:
            name = struct.unpack_from('<I', data, position + name_offset)[0]
            if not name:
                break
            start = get_offset(name)
            names.add(data[start:data.index(b'\0', start)].decode('ascii').lower())
            position += size
    return names


def get_manifests(path):
    """The embedded manifests (resources of the type 24) of a program, one text for each name and language"""
    kernel = ctypes.WinDLL('kernel32', use_last_error=True)
    pointer = ctypes.c_void_p
    name_callback = ctypes.WINFUNCTYPE(ctypes.c_int, pointer, pointer, pointer, pointer)
    language_callback = ctypes.WINFUNCTYPE(ctypes.c_int, pointer, pointer, pointer, ctypes.c_ushort, pointer)
    kernel.LoadLibraryExW.argtypes = [ctypes.c_wchar_p, pointer, ctypes.c_ulong]
    kernel.FindResourceExW.argtypes = [pointer, pointer, pointer, ctypes.c_ushort]
    kernel.LoadResource.argtypes = kernel.SizeofResource.argtypes = [pointer, pointer]
    kernel.LockResource.argtypes = kernel.FreeLibrary.argtypes = [pointer]
    kernel.EnumResourceNamesW.argtypes = [pointer, pointer, name_callback, pointer]
    kernel.EnumResourceLanguagesW.argtypes = [pointer, pointer, pointer, language_callback, pointer]
    for function in (kernel.LoadLibraryExW, kernel.FindResourceExW, kernel.LoadResource, kernel.LockResource):
        function.restype = pointer
    module = kernel.LoadLibraryExW(str(path.resolve()), None, 0x22)     # Only as data, no code runs
    if not module:
        raise ctypes.WinError(ctypes.get_last_error())
    texts = []

    def on_language(_, kind, name, language, __):
        resource = kernel.FindResourceExW(module, kind, name, language)
        address = kernel.LockResource(kernel.LoadResource(module, resource))
        texts.append(ctypes.string_at(address, kernel.SizeofResource(module, resource)).decode('utf-8-sig').replace("'", '"'))
        return 1

    def on_name(_, kind, name, __):
        kernel.EnumResourceLanguagesW(module, kind, name, language_function, None)
        return 1

    language_function = language_callback(on_language)
    kernel.EnumResourceNamesW(module, 24, name_callback(on_name), None)
    kernel.FreeLibrary(module)
    return texts


def check_folder(folder, files):
    problems = [f'missing file: {name}' for name in REQUIRED_FILES if name.lower() not in files]

    for path in sorted(LICENSES.iterdir()):
        name = path.name.lower()
        if path.suffix.lower() == '.txt' and path.name not in UNUSED_LICENSES and f'licenses/{name}' not in files and f'ocr/licenses/{name}' not in files:
            problems.append(f'missing license text: {path.name}')

    for key, parts in MANIFESTS.items():
        if key in files:
            name = files[key][0]
            manifests = get_manifests(folder / name)
            if len(manifests) != 1:
                problems.append(f'{name} has {len(manifests)} manifests')
            problems += [f'the manifest of {name} has no {part}' for text in manifests for part in parts if part not in text]

    system = pathlib.Path(os.environ['SystemRoot']) / 'System32'
    loaded = set()
    for key, (name, _) in files.items():
        if not key.endswith(('.dll', '.exe')):
            continue
        try:
            imports = get_imports(folder / name)
        except (ValueError, struct.error) as error:
            problems.append(f'{name}: {error}')
            continue
        loaded |= imports
        for library in sorted(imports):
            if DEBUG_RUNTIME.fullmatch(library):
                problems.append(f'{name} is a debug build, it loads {library}')
            elif library in files or library.startswith(('api-ms-win-', 'ext-ms-win-')):
                continue
            elif MSVC_RUNTIME.fullmatch(library) or not (system / library).is_file():
                problems.append(f'{name} loads {library}, which is not in the folder')

    for key, (name, _) in files.items():
        if key.endswith('.dll') and '/' not in key and key not in loaded and name not in REQUIRED_FILES and not MSVC_RUNTIME.fullmatch(key):
            problems.append(f'{name} is loaded by nobody')
    return problems


class MsiDatabase:
    """A read only MSI file (msi.dll of Windows)"""

    def __init__(self, path):
        self.msi = ctypes.WinDLL('msi')
        self.database = ctypes.c_ulong()
        self.check(self.msi.MsiOpenDatabaseW(str(path), None, ctypes.byref(self.database)))

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.msi.MsiCloseHandle(self.database)

    @staticmethod
    def check(result):
        if result != 0:
            raise ctypes.WinError(result)

    def get_text(self, record, field):
        size = ctypes.c_ulong(0)
        self.msi.MsiRecordGetStringW(record, field, ctypes.create_unicode_buffer(1), ctypes.byref(size))
        size.value += 1
        text = ctypes.create_unicode_buffer(size.value)
        self.check(self.msi.MsiRecordGetStringW(record, field, text, ctypes.byref(size)))
        return text.value

    def select(self, query, columns):
        view = ctypes.c_ulong()
        self.check(self.msi.MsiDatabaseOpenViewW(self.database, query, ctypes.byref(view)))
        try:
            self.check(self.msi.MsiViewExecute(view, 0))
            rows = []
            while True:
                record = ctypes.c_ulong()
                result = self.msi.MsiViewFetch(view, ctypes.byref(record))
                if result == 259:   # ERROR_NO_MORE_ITEMS
                    return rows
                self.check(result)
                rows.append([self.get_text(record, field + 1) for field in range(columns)])
                self.msi.MsiCloseHandle(record)
        finally:
            self.msi.MsiCloseHandle(view)


def get_msi_files(path, problems):
    with MsiDatabase(path) as database:
        directories = {name: (parent, default.split(':')[0].split('|')[-1])
                       for name, parent, default in database.select('SELECT `Directory`, `Directory_Parent`, `DefaultDir` FROM `Directory`', 3)}
        components = {}
        for name, directory, attributes in database.select('SELECT `Component`, `Directory_`, `Attributes` FROM `Component`', 3):
            components[name] = directory
            if not int(attributes) & 256:
                problems.append(f'the component {name} is not 64-bit')
        files = {}
        for component, name, size in database.select('SELECT `Component_`, `FileName`, `FileSize` FROM `File`', 3):
            parts = [name.split('|')[-1]]
            directory = components[component]
            while directory != 'INSTALLFOLDER':
                directory, part = directories[directory]
                parts.insert(0, part)
            files['/'.join(parts)] = int(size)
        return files


def check_package(path, files):
    problems = []
    is_msix = path.suffix.lower() == '.msix'
    if path.suffix.lower() == '.msi':
        packaged = get_msi_files(path, problems)
    else:
        with zipfile.ZipFile(path) as archive:
            packaged = {urllib.parse.unquote(info.filename) if is_msix else info.filename: info.file_size for info in archive.infolist() if not info.is_dir()}
    packaged = {name.replace('\\', '/').lower(): (name, size) for name, size in packaged.items()}

    expected = {key: value for key, value in files.items() if is_msix or not MSIX_FILES.fullmatch(key)}
    if is_msix:
        packaged = {key: value for key, value in packaged.items() if key not in MSIX_OWN_FILES}
    problems += [f'missing file: {name}' for key, (name, _) in expected.items() if key not in packaged]
    problems += [f'extra file: {name}' for key, (name, _) in packaged.items() if key not in expected]
    # MakeAppx writes the manifest again
    problems += [f'other size of {name}: {packaged[key][1]} instead of {size}' for key, (name, size) in expected.items()
                 if key in packaged and packaged[key][1] != size and key != 'appxmanifest.xml']
    return problems


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return 2
    folder = pathlib.Path(sys.argv[1])
    files = get_folder_files(folder)
    if 'pdf4qt.exe' not in files:
        print(f'{folder} has no PDF4QT.exe')
        return 1

    has_problems = False
    for path in [folder] + [pathlib.Path(argument) for argument in sys.argv[2:]]:
        problems = check_folder(folder, files) if path is folder else check_package(path, files)
        for problem in problems:
            print(f'::error::{path.name}: {problem}' if os.environ.get('GITHUB_ACTIONS') else f'{path.name}: {problem}')
        if not problems:
            print(f'{path.name}: checked, no problem ({len(files)} files)')
        has_problems |= bool(problems)
    return 1 if has_problems else 0


if __name__ == '__main__':
    sys.exit(main())
