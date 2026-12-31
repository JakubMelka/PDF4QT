[![CI](https://github.com/JakubMelka/PDF4QT/actions/workflows/ci.yml/badge.svg)](https://github.com/JakubMelka/PDF4QT/actions/workflows/ci.yml)

# PDF4QT

**(c) Jakub Melka 2018-2026**

**Mgr.Jakub.Melka@gmail.com**

**https://jakubmelka.github.io/**

This software is consisting of PDF rendering library, desktop application
PDF4QT, and command line tool PdfTool. PDF4QT is one application for viewing,
editing, page manipulation and comparison of PDF documents. Software is
implementing PDF functionality based on PDF Reference 2.0. It is written and
maintained by Jakub Melka.

*Software works on Microsoft Windows / Linux.*

Software is provided without any warranty of any kind.

Should you find this software beneficial, your support would be greatly appreciated [:heart: Sponsor](https://github.com/sponsors/JakubMelka)!

## 1. ACKNOWLEDGEMENTS

This software is based in part on the work of the Independent JPEG Group.

Portions of this software are copyright © 2019 The FreeType
Project (www.freetype.org). All rights reserved.

## 2. LEGAL ISSUES

This software was originally licensed under the GNU Lesser General Public License version 3 (LGPLv3).
As of April 27, 2025, the project has been relicensed under the MIT License by the original author.
The change to the MIT License was made to provide greater freedom and flexibility for both open-source and commercial use, reduce legal complexity, and encourage broader adoption and contribution.

Please see the attached LICENSE.txt file for details.

This software also uses several third-party libraries, and users must comply with the licenses of those third-party components.

## 3. FEATURES

Software have following features (the list is not complete):

- [x] multithreading support
- [x] encryption
- [x] color management
- [x] optional content handling
- [x] text layout analysis
- [x] signature validation
- [x] annotations
- [x] form filling
- [x] text to speech capability
- [x] editation
- [x] file attachments
- [x] optimalization (compressing documents)
- [x] command line tool
- [x] audio book conversion
- [x] internal structure inspector
- [x] compare documents
- [x] static XFA support (readonly, simple XFA only)
- [x] electronically/digitally sign documents
- [x] public key security encryption
- [x] OCR - text recognition of scanned documents with a searchable invisible text layer (Tesseract)

## 4. THIRD PARTY LIBRARIES

Several third-party libraries are used. The texts of their licenses are in the folder `3rdparty_licenses` and in every package.

1. libjpeg, see https://www.ijg.org/
2. FreeType, see https://www.freetype.org/index.html, FTL license used
3. OpenJPEG, implementing Jpeg2000, see https://www.openjpeg.org/, 2-clause MIT license
4. Qt, https://www.qt.io/, LGPL license used
5. OpenSSL, https://www.openssl.org/, Apache 2.0 license
6. LittleCMS, http://www.littlecms.com/
7. zlib, https://zlib.net/
8. Blend2D, https://blend2d.com/
9. Tesseract OCR, https://github.com/tesseract-ocr/tesseract, Apache 2.0 license (optional, see `PDF4QT_ENABLE_OCR`)
10. Leptonica, http://www.leptonica.org/, BSD 2-clause license (dependency of Tesseract)
11. Tesseract language models (tessdata_fast / tessdata_best), https://github.com/tesseract-ocr/tessdata_fast, Apache 2.0 license
12. Adobe Core 14 AFM font metrics, https://download.macromedia.com/pub/developer/opentype/tech-notes/Core14_AFMs.zip, Adobe AFM license (APAFML), see `Pdf4QtLibCore/afm` and `3rdparty_licenses/Adobe_Core14_AFM_license.txt`
13. Adobe CMap Resources, https://github.com/adobe-type-tools/cmap-resources, and Adobe Glyph List, https://github.com/adobe-type-tools/agl-aglfn, BSD 3-clause license

## 5. CONTRIBUTIONS

Contributions are welcome!

Since the project is now licensed under the MIT License, contributions can be freely submitted without the need to sign a Contributor License Agreement (CLA).
However, all contributions must be made under the terms of the MIT License to ensure license consistency across the project.

You are encouraged to contribute by testing, offering feedback, providing advice, or submitting code improvements.

## 6. INSTALLING

### Windows

The [Release page](https://github.com/JakubMelka/PDF4QT/releases) lists binaries for Windows, both with and without an installer.

### Arch Linux

A [pdf4qt-git](https://aur.archlinux.org/packages/pdf4qt-git) package is available in the AUR.

### Linux - Flatpak/AppImage

For other Linux distributions, there are two options available. A Flatpak package can be accessed at [Flathub](https://flathub.org/apps/io.github.JakubMelka.Pdf4qt).
Alternatively, an AppImage is available in the Releases section. The AppImage format is designed to work on nearly all Linux systems.
Historically, a .deb package was also offered, but it has been discontinued due to compatibility issues with some Linux distributions.
The executable names are: PDF4QT and PdfTool. Releases before the version 2.0 contain several applications (Editor, Viewer, PageMaster, Diff and LaunchPad) instead of PDF4QT.

## 7. COMPILING

This software can be compiled on both Windows and Linux. A compiler supporting the C++20 standard is needed.

On Windows, you can use Visual Studio 2022 or MSYS2 UCRT64 (MinGW-w64 GCC).

On Linux, a GCC version >= 8 should work, altough we tested it with GCC 11.

### MSYS2 UCRT64

Start an [MSYS2 UCRT64 shell](https://www.msys2.org/docs/environments/) and install the 64-bit Windows build tools and libraries.

```bash
pacman -S --needed mingw-w64-ucrt-x86_64-{gcc,binutils,cmake,ninja,python} \
  mingw-w64-ucrt-x86_64-qt6-{base,tools,svg,imageformats,speech,translations} \
  mingw-w64-ucrt-x86_64-{openssl,zlib,freetype,openjpeg2,libjpeg-turbo,libpng,lcms2,clipper2,sqlite3}
```

Build [Blend2D](https://github.com/blend2d/blend2d) with the same compiler. For example, use the revision pinned in
[`vcpkg/overlays/general/blend2d/portfile.cmake`](vcpkg/overlays/general/blend2d/portfile.cmake) and install it to a separate directory.
The example disables the optional JIT to avoid a separate AsmJit build. Run the following from the PDF4QT source directory with Blend2D checked out alongside it.

```bash
cmake -S ../blend2d -B build-blend2d -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DBLEND2D_NO_JIT=ON -DBLEND2D_STATIC=ON
cmake --build build-blend2d
cmake --install build-blend2d --prefix "$PWD/build-blend2d/install"
cmake -S . -B build-ucrt64 -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/UCRT64.cmake \
  -DCMAKE_PREFIX_PATH="$PWD/build-blend2d/install" -DCMAKE_BUILD_TYPE=Release \
  -DPDF4QT_ENABLE_OCR=OFF
cmake --build build-ucrt64
ctest --test-dir build-ucrt64 --output-on-failure
```

Use the UCRT64 build of CMake or pass `-DPDF4QT_UCRT64_ROOT=C:/msys64/ucrt64` for a custom installation.
Run `build-ucrt64/bin/PDF4QT.exe` in this shell to load the matching runtime DLLs and Qt plugins.
OCR requires a UCRT64 build of Tesseract and Leptonica. The scanner backend requires WIA 2.0 transfer interfaces
and WRL. Set `PDF4QT_SCANNER_REQUIRED=ON` to reject a build without scanner support.

#### Packaging the Windows runtime

Use Python 3.9 or newer. The packaging targets use the Qt6 installation selected by CMake.
Run the following in the same UCRT64 shell after configuring a Release build.

```bash
cmake --build build-ucrt64 --target test-deploy
cmake --build build-ucrt64 --target release-zip
cmake --build build-ucrt64 --target verify-deploy
```

The `deploy` target stages `PDF4QT.exe`, `PdfTool.exe`, their libraries, translations, notices and enabled OCR
data in `build-ucrt64/dist`. It runs the selected prefix's `qtpaths` and `windeployqt`, writes `qt.conf`, and
adds runtime plugins for images, SVG icons, speech, network access and TLS. It follows normal, delay-loaded
and forwarded PE imports recursively, including the plugins, using the UCRT64 bin directory for missing DLLs.
It also includes the OpenSSL legacy provider needed to read older PKCS#12 files.

On Windows, deployment runs `PDF4QT.exe --version` and a temporary Qt probe with the development directories
removed from the search path. The probe checks the Windows platform, TLS, JPEG and SVG plugins without
a network request. The deployment replaces a previously generated bundle only after validation.
`verify-deploy` rechecks the file hashes and imports recorded in `deployment-manifest.json`.
`release-zip` runs deployment and writes `PDF4QT-<version>-UCRT64.zip` in the build directory.
Extract the whole ZIP together. To include the runtime in a normal CMake installation, set
`-DPDF4QT_INSTALL_DEPENDENCIES=ON`, build the default target, then run `cmake --install`.

#### Cross-compiling from Linux

Install a UCRT-targeting `x86_64-w64-mingw32` GCC toolchain including `windres`. Extract the Windows dependency
packages into a common prefix and install the UCRT64 build of Blend2D there. Use the same Qt version for the
host tools (including Linguist Tools) and the target libraries. Configure a fresh build tree with the paths
to the target prefix and the host Qt installation.

```bash
cmake -S . -B build-cross-ucrt64 -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/UCRT64.cmake \
  -DPDF4QT_UCRT64_ROOT=/opt/msys64/ucrt64 -DQT_HOST_PATH=/opt/qt-host \
  -DCMAKE_BUILD_TYPE=Release -DPDF4QT_ENABLE_OCR=OFF
cmake --build build-cross-ucrt64 --target Pdf4QtApp PdfTool
```

The toolchain looks up programs on the host and libraries, headers and package configurations in the target prefix.
Configuration checks the compiler's UCRT and x86-64 target macros before looking for Qt. Run the resulting binaries
and tests on Windows with the corresponding UCRT64 runtime dependencies. The cross-build `release-zip`
target collects the Windows plugins and audits PE imports using the extracted target prefix. It skips
`windeployqt` and records the Windows startup check as skipped in the deployment manifest.

### Compiling with vcpkg

1. Install [vcpkg](https://vcpkg.io/en/getting-started.html)

        git clone https://github.com/Microsoft/vcpkg.git
        ./vcpkg/bootstrap-vcpkg.sh -disableMetrics
        VCPKG_ROOT=$(pwd)/vcpkg

    Check that vcpkg path is correct: `$VCPKG_ROOT/vcpkg --version`.

2. Build PDF4QT

    2.1 Clone repo

        git clone https://github.com/JakubMelka/PDF4QT
        cd PDF4QT

    2.2 Configure

        cmake -B build -S . -DPDF4QT_INSTALL_QT_DEPENDENCIES=0 -DCMAKE_TOOLCHAIN_FILE=$VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake -DCMAKE_INSTALL_PREFIX='/' -DCMAKE_BUILD_TYPE=Release

   (One user reported success with `-DCMAKE_INSTALL_PREFIX=''` instead, as otherwise all there paths were prepended with `/usr` (causing `/usr/usr...`

    For a debug build, append `-DCMAKE_BUILD_TYPE=Debug`.

    It is recommended to set the VCPKG_OVERLAY_PORTS variable to 'PDF4QT/vcpkg/overlays/linux' to prevent crashes due to the incompatible LIBPNG library on some Linux systems.

    2.3 Build

        cmake --build build

    Use the [`-j` switch](https://cmake.org/cmake/help/latest/manual/cmake.1.html#cmdoption-cmake-build-j) to build multiple files in parallel.

    2.4 Install

        sudo cmake --install build

    To uninstall, run `sudo xargs rm < ./build/install_manifest.txt`.

### Using Qt Creator (both Windows/Linux)
1. Download Qt 6.9 or higher, and VCPKG package manager (https://vcpkg.io/en/index.html)
2. Open Qt Creator and configure the project
3. Build
 
### CMAKE Compilation Options

Several important compilation options are available and should be set before building. On Windows,
CMake can prepare a script to create a *.msi installer package (`WixInstaller/createInstaller.ps1` in the build
directory, after the installation; it needs WiX Toolset 3.14 and Python).

|                  Option                | Platform |     Description                                          |
| ------------------------------------   | ---------|--------------------------------------------------------- |
| `PDF4QT_INSTALL_MSVC_REDISTRIBUTABLE`  | Windows  |Includes MSVC redistributable in installation             |
| `PDF4QT_INSTALL_PREPARE_WIX_INSTALLER` | Windows  |Prepare .msi installator using Wix installer              |
| `PDF4QT_INSTALL_DEPENDENCIES`          | Any      |Install dependent libraries into installation directory   |
| `PDF4QT_INSTALL_QT_DEPENDENCIES`       | Any      |Install Qt dependent libraries into installation directory|
| `VCPKG_OVERLAY_PORTS`                  | Linux    |Set it to prevent crashes with incompatible libpng library|
| `PDF4QT_ENABLE_OCR`                    | Any      |Build the OCR feature (Tesseract engine), ON by default   |
 
Following important variables should be set or checked before any attempt to compile this project:

|                  Variable              | Platform |     Description                                          |
| ------------------------------------   | ---------|--------------------------------------------------------- |
| `PDF4QT_QT_ROOT`                       | Any      |Qt installation directory                                 |
| `QT_CREATOR_SKIP_VCPKG_SETUP`          | Any      |Enable or disable automatic vcpkg setup                   |
| `CMAKE_PROJECT_INCLUDE_BEFORE`         | Any      |Should be set to package manager auto setup               |
| `CMAKE_TOOLCHAIN_FILE`                 | Any      |Should be set to toolchain                                |
| `CMAKE_BUILD_TYPE`                     | Any      |Can be Release (default) or Debug                         |

#### Sample setup on Windows

Following set of variables gives sample setup for MS Windows. It is minimal initial configuration
to be able to built Debug build on MS Windows.

| Key                             | Value                                                        |
| ------------------------------- | -------------------------------------------------------------|
| `CMAKE_BUILD_TYPE`              | Debug                                                        |
| `CMAKE_CXX_COMPILER`            | %{Compiler:Executable:Cxx}                                   |
| `CMAKE_C_COMPILER`              | %{Compiler:Executable:C}                                     |
| `CMAKE_GENERATOR`               | Ninja                                                        |
| `CMAKE_PREFIX_PATH`             | %{Qt:QT_INSTALL_PREFIX}                                      |
| `CMAKE_PROJECT_INCLUDE_BEFORE`  | %{IDE:ResourcePath}/package-manager/auto-setup.cmake         |
| `CMAKE_TOOLCHAIN_FILE`          | %{Qt:QT_INSTALL_PREFIX}/lib/cmake/Qt6/qt.toolchain.cmake     |
| `PDF4QT_QT_ROOT`                | C:/Programming/Qt/6.4.0/msvc2019_64                          |
| `QT_QMAKE_EXECUTABLE`           | %{Qt:qmakeExecutable}                                        |


### Tested Compilers - Windows
 - Visual Studio 2022 (Microsoft Visual C++ Compiler 17.1)
 
### Tested Compilers - Linux
 - GCC 13.1.1

## 8. DISCLAIMER

I wrote this project in my free time. I hope you will find it useful!
