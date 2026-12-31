<!-- README.md | README.md | rev 1.9.0 -->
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
14. [image-processing](https://github.com/VioletGiraffe/image-processing), Apache 2.0, included in [third_party/image-processing](third_party/image-processing)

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

Start with a full checkout or a complete source ZIP. A patch ZIP contains only changed files
and must be applied over its matching source tree. Open the [MSYS2 UCRT64 shell](https://www.msys2.org/docs/environments/)
in the directory containing `Makefile.msys2`, `CMakeLists.txt`, `cmake` and `Pdf4QtLibCore`.
Install GNU Make once, then use [Makefile.msys2](Makefile.msys2) for build and packaging steps.

```bash
pacman -S --needed make
make -f Makefile.msys2 check-source
make -f Makefile.msys2 list-packages
make -f Makefile.msys2 deps
make -f Makefile.msys2 JOBS=4
make -f Makefile.msys2 install
```

The default `READER_ONLY=ON` builds a standalone `PDF4QT.exe`. It opens local PDF files in tabs
and supports continuous, single-page and facing-page layouts, rotation, zoom, full screen,
document outlines, internal links, text selection, search and printing. Annotations and forms
are displayed read-only. The reader does not save changes, launch external links, run document
actions outside the PDF or keep a document history database.

The reader links the PDF4QT Core and Widgets libraries. It skips the editor application library,
Fluent UI, SQLite, OCR, hardware scanning, speech, MCP, Qt Network and Qt SVG. It does not look
for Tesseract, Leptonica, OpenMP, Qt TextToSpeech or Qt Multimedia. The only code shared from
the Fluent source directory is a Qt object lifetime helper compiled into Widgets.

Open a document with Ctrl+O or drop it on the window. Ctrl+G selects a page. Ctrl+F opens
search, F3 and Shift+F3 move between matches, F12 toggles the contents pane when the PDF has
an outline, and F11 toggles full screen. Use Ctrl+P to print and Ctrl+W to close the current tab.

In **View**, choose **Facing pages** and check **First page on right side** to show the
cover on the right, then pages 2 and 3 together. Uncheck it to pair pages 1 and 2.
Each tab remembers its own choice when switching layouts.

Check **View → Auto-crop Pages** to hide white margins. The reader checks visible pages
in the background and remembers their bounds in that tab. It starts inside the PDF crop
box and treats pixels with red, green and blue values of at least 250 as white. Blank
pages keep their original size. Very faint marks can be treated as paper. Uncheck the
option to see the full margins again. The file and printed pages stay unchanged.

**Fit width** (Ctrl+2), **Fit height** (Ctrl+3) and **Fit page** (Ctrl+0) use the displayed
dimensions as soon as the margins are known. In facing mode they fit the whole spread.

To switch an existing tree to the reader, rerun the build commands above. Use
`make -f Makefile.msys2 deploy` for a clean portable runtime in `build/ucrt64/dist`.
An existing install directory can retain DLLs from an older build. Use a separate `PREFIX`
for a clean installation, or use `BUILD_DIR=build/ucrt64-reader` on every command to keep
the two builds separate.

`packages` installs the listed MSYS tools and UCRT64 packages with pacman, including GCC,
Qt6, Clipper2, image codecs, color management libraries and OpenSSL. The list covers direct
dependencies. Pacman can also install dependencies of those packages.
The `deps` target builds static Blend2D. The makefile contains the revisions and SHA-512
checksums for Blend2D and optional AsmJit. MSYS2 does not require vcpkg, its overlay files
or an awk command to find these values. Run `make -f Makefile.msys2 test-makefile` to
check the dependency recipes offline and compare the pins with the overlays when available.

The build looks for `distfiles/blend2d-<revision>.tar.gz` and, with `JIT=ON`,
`distfiles/asmjit-<revision>.tar.gz`. Set `DISTFILES_DIR` to use another archive directory.
Missing archives are downloaded from GitHub. The build checks every archive before extraction
and stops on a checksum mismatch. It keeps extracted sources and build products in
`build/ucrt64/deps`. If the required packages are installed, you can also supply existing
source directories with `BLEND2D_SOURCE` and, for JIT builds, `ASMJIT_SOURCE`.

The reader and editor compile the bundled `image-processing` sources into the static
`Pdf4QtImageProcessing` library and link it into `Pdf4QtLibCore`. This requires no extra
MSYS2 package, runtime DLL or OpenMP installation. The default filter uses Catmull-Rom
for enlargement and Lanczos3 for reduction independently on each axis. Bitonal scans
and stencils use area coverage when shrinking to keep fine strokes legible.

SIMD is enabled by default (`SIMD=ON`, CMake `PDF4QT_ENABLE_SIMD=ON`). On x64 the
resizer selects SSE4.1, AVX or AVX2 with FMA at runtime. ARM64 uses NEON. To exercise
the smooth fallback without SIMD, pass `SIMD=OFF` to the makefile. This keeps the
reader-only profile and its dependency list unchanged.

The library handles 8-bit channels on x64 with SSE4.1 or newer and on ARM64 with NEON.
Other CPUs and higher-precision images use smooth filtering. The transparency renderer
preserves floating-point color, opacity and spot channels. At extreme zoom or under skew,
the paint engine filters the visible area without allocating a full enlarged image.
Raster filtering remains enabled even for older settings that requested nearest neighbor.

The makefile selects native UCRT64 GCC and CMake. GNU Make runs the generated MSYS Makefiles for
the project and Qt tools. Release builds use `-O3 -fomit-frame-pointer` for C and C++, including
Blend2D. The repository pins Blend2D 0.21.2. The synchronous overlay rendering workaround applies
only to builds using Blend2D 0.22.1.

`JOBS` defaults to 2. Set `BUILD_DIR` to change the build directory and `PREFIX` to change the
install prefix, which defaults to `build/ucrt64/install`. Run `build/ucrt64/bin/PDF4QT.exe` in
the UCRT64 shell, or start the installed copy in `build/ucrt64/install/bin`.

Use the same options for dependency installation, builds and packaging.
For the full editor, use `READER_ONLY=OFF`. Enabling any editor feature below also selects
the editor automatically unless you explicitly set `READER_ONLY=ON`, which rejects conflicting
options. The JIT option works with both interfaces. Speech and MCP are independent and both
default to OFF in the makefile.

```bash
make -f Makefile.msys2 READER_ONLY=OFF deps
make -f Makefile.msys2 READER_ONLY=OFF JOBS=4
```

| Option or target | Effect |
| --- | --- |
| `READER_ONLY=OFF` | Builds the full interface with the application and Fluent libraries, SQLite, Qt Network, Qt SVG and the scanner interface. Hardware scanning still requires `SCANNER=ON`. |
| `OCR=ON` | Adds Tesseract and Leptonica. CMake checks for C++ OpenMP only if the Tesseract target declares it. |
| `SCANNER=ON` | Probes the Windows SDK for WIA 2.0 transfer interfaces and WRL. Add `CMAKE_ARGS=-DPDF4QT_SCANNER_REQUIRED=ON` to require them. |
| `SPEECH=ON` | Adds `qt6-speech` and `qt6-multimedia` for Read Aloud, speech settings and Create Audio Book. Includes the speech and multimedia runtime plugins. |
| `MCP=ON` | Enables the MCP server, the AI page and its commands. Uses the Qt Network module already required by the application. |
| `EXTRAS=ON` | Builds and packages `PdfTool.exe` alongside the app and enables the gallery, JBIG2 viewer and generators as separate build targets. |
| `JIT=ON` | Embeds AsmJit in Blend2D to accelerate rendering. |
| `PRINTER_PROPERTIES=ON` | Enables the Windows driver settings dialog if Qt's private PrintSupport headers are available. |
| `make -f Makefile.msys2 test JOBS=4` | Runs the reader tests by default. Add `READER_ONLY=OFF` for the full suite and its PdfTool and gallery dependencies. |

The makefile sets `QT_NO_PRIVATE_MODULE_WARNING=ON`. For targets that use private Qt headers,
keep the runtime matched to the Qt build used to compile them.

#### Packaging the Windows runtime

The deployment targets use Python 3.9 or newer and the same Qt6 installation as the build.

```bash
make -f Makefile.msys2 test-deploy
make -f Makefile.msys2 release-zip
make -f Makefile.msys2 verify-deploy
```

The `deploy` target stages `PDF4QT.exe`, its libraries, translations and notices in
`build/ucrt64/dist`. It adds `PdfTool.exe` and OCR data when enabled. The reader checks the Qt prefix and version
with `qtpaths` on Windows and copies only the Windows platform, JPEG, ICO, style and printing
plugins. The full editor also uses `windeployqt` and includes SVG, network and TLS plugins.
Deployment writes `qt.conf`. It follows normal, delay-loaded
and forwarded PE imports recursively, including the plugins, using the UCRT64 bin directory for missing DLLs.
It includes the OpenSSL legacy provider needed to read older PKCS#12 files. When the Qt OpenSSL
plugin is installed, deployment checks its DLL imports and those of the provider for a matching
OpenSSL 3 or 4 runtime pair. If neither identifies a version, keep just one complete x64 pair
in the selected prefix. Mixed or ambiguous pairs stop deployment.

On Windows, deployment runs `PDF4QT.exe --version` and a temporary Qt probe with the development directories
removed from the search path. The probe checks the Windows platform and JPEG support, plus ICO for the
reader or TLS and SVG for the editor. It makes no network request. It loads the OpenSSL backend explicitly when packaged. The deployment replaces a previously generated bundle only after validation.
`verify-deploy` rechecks the file hashes and imports recorded in `deployment-manifest.json`.
`release-zip` runs deployment and writes `PDF4QT-<version>-UCRT64.zip` in the build directory.
Extract the whole ZIP together. The makefile's `install` target includes this runtime.

#### Cross-compiling from Linux

Install a UCRT-targeting `x86_64-w64-mingw32` GCC toolchain including `windres`. Extract the Windows dependency
packages into a common prefix and install the UCRT64 build of Blend2D there. Use the same Qt version for the
host tools (including Linguist Tools) and the target libraries. Configure a fresh build tree with the paths
to the target prefix and the host Qt installation.

```bash
cmake -S . -B build-cross-ucrt64 -G "Unix Makefiles" -DCMAKE_TOOLCHAIN_FILE=cmake/UCRT64.cmake \
  -DPDF4QT_UCRT64_ROOT=/opt/msys64/ucrt64 -DQT_HOST_PATH=/opt/qt-host \
  -DCMAKE_BUILD_TYPE=Release -DPDF4QT_READER_ONLY=ON -DPDF4QT_ENABLE_OCR=OFF -DPDF4QT_ENABLE_SCANNER=OFF \
  -DPDF4QT_ENABLE_SPEECH=OFF -DPDF4QT_ENABLE_MCP=OFF -DPDF4QT_ENABLE_PRINTER_PROPERTIES=OFF \
  -DPDF4QT_BUILD_TESTS=OFF -DPDF4QT_BUILD_EXTRAS=OFF
cmake --build build-cross-ucrt64 --target Pdf4QtApp release_translations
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
| `PDF4QT_READER_ONLY`                   | Any      |Build only the standalone reader. Defaults to OFF in CMake and ON in Makefile.msys2. |
| `PDF4QT_ENABLE_SIMD`                   | x64, ARM64 | Build the static image resizer with CPU dispatch. Defaults to ON. |
| `PDF4QT_ENABLE_SPEECH`                 | Any      |Build speech and Read Aloud, OFF by default on UCRT64     |
| `PDF4QT_ENABLE_MCP`                    | Any      |Build the MCP server and AI page, OFF by default on UCRT64|
 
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
