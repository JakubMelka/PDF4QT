# Build

    cmake -B build -S . -DCMAKE_TOOLCHAIN_FILE=$VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake -DCMAKE_BUILD_TYPE=Debug
    cmake --build build -j

The vcpkg toolchain is required; Qt 6.9 is the minimum of the project. Options: `PDF4QT_BUILD_ONLY_CORE_LIBRARY` (no GUI target, no application), `PDF4QT_BUILD_TESTS` (ON), `PDF4QT_QT_ROOT` (needed when installing the Qt dependencies), `PDF4QT_INSTALL_TO_USR`, `PDF4QT_ENABLE_OCR` (Tesseract), `PDF4QT_ENABLE_SCANNER` (ON; WIA on Windows, SANE on Linux when `sane/sane.h` of `libsane-dev` is found, else the tool says "not available"), `PDF4QT_SCANNER_REQUIRED` (OFF; ON in the Linux workflows: the configuration fails without a backend) ([scanner.md](scanner.md)), `PDF4QT_ENABLE_PCH` (ON), `PDF4QT_ENABLE_COVERAGE`, `PDF4QT_ENABLE_VALGRIND_ANNOTATIONS`, `PDF4QT_ENABLE_MSVC_ASAN` (AddressSanitizer of MSVC cl: `/fsanitize=address`, `_DISABLE_STL_ANNOTATION`, `/Ob1`, `/Z7`, `/DEBUG /INCREMENTAL:NO`; only Release / RelWithDebInfo of a single-configuration generator, Debug fails the configuration) ([checks.md](checks.md)). On Linux set `VCPKG_OVERLAY_PORTS=vcpkg/overlays/linux:vcpkg/overlays/general` - the libpng of vcpkg crashes otherwise.

## Trees of the development machine

- `build/msvc2022_debug`: Ninja + MSVC debug, Qt 6.9.0 at `E:/Programming/Qt/6.9.0/msvc2022_64`.
- Without it the Qt Creator tree `build/Desktop_Qt_6_11_2_MSVC2026_64bit_Release` (Release, Qt 6.11.2, `VCPKG_MANIFEST_INSTALL=OFF`): after a change of `vcpkg.json` run by hand `vcpkg install --x-manifest-root=. --x-install-root=<build>/vcpkg_installed --overlay-ports=vcpkg/overlays/general`. The same after a change of an overlay port. The port of Clipper2 has a patch against an endless loop of 2.0.1; the Flatpak manifest does not use vcpkg and makes the same change by `sed`, so both are changed (or removed with a newer version) together.
- Build by a `.bat` written to the scratchpad, which calls `vcvars64.bat`, `cd /d` into the tree and runs `ninja <target>` - nested quotes are mangled otherwise.
- A tree configured by `CMAKE_PREFIX_PATH` to the `vcpkg_installed` of the Qt Creator tree (no vcpkg toolchain) in RelWithDebInfo needs `"-DCMAKE_MAP_IMPORTED_CONFIG_RELWITHDEBINFO=RelWithDebInfo;Release;None"` (quoted: semicolons; the toolchain sets it); otherwise the debug libraries of vcpkg are linked (LNK2038 `_ITERATOR_DEBUG_LEVEL` with `Clipper2.lib`).
- Executables need Qt's `bin` on `PATH`; QtTest stdout is swallowed by some shells here, so run with `-o result.txt,txt` and read the file.

## GitHub workflows

- Windows (`ci.yml`, `WindowsInstall.yml`) builds by the generator of Visual Studio. MSBuild runs in parallel only whole projects; the sources of one project are compiled in parallel by `/MP`, and `UseMultiToolTask` + `EnforceProcessCountAcrossBuilds` (`CMAKE_VS_GLOBALS`) keep one limit of the compilers for all projects. [CMakeLists.txt](../CMakeLists.txt) sets them for this generator only.
- The number of the jobs is the number of the processors of the runner (`--parallel "$(nproc)"`), never a constant; `-j` without a number is unlimited for Makefiles. Flatpak uses the default of Ninja.
- The workflows of the packages (Windows_MSI, Linux_AppImage, Linux_Flatpak) build without the tests (`PDF4QT_BUILD_TESTS=OFF`), only `ci.yml` builds them.

## Precompiled headers

`PDF4QT_ENABLE_PCH` precompiles the headers of Qt and of the standard library listed in [cmake/PrecompiledHeaders.cmake](../cmake/PrecompiledHeaders.cmake), chosen by measured parse times (the method is in the file) - never a header of PDF4QT or of the system (`<windows.h>`). A clean Release build went from 217 s to 138 s on 32 threads. `CMAKE_DISABLE_PRECOMPILE_HEADERS=ON` turns them off too.

- A test reuses the precompiled header of a donor with the same Qt modules (`UnitTestsPchCore`: Core, Gui; `UnitTestsPchWidgets`: + Widgets; `UnitTestsAppDocumentFixture`: + Network; `UnitTestsMcpTestClient`: Core, Network). What `<QtTest>` declares depends on `QT_GUI_LIB` / `QT_WIDGETS_LIB` / `QT_NETWORK_LIB`, and on MSVC the macros of the precompiled header win silently (`QTEST_MAIN` would create another application class), so `pdf4qt_check_pch_donors` fails the configuration for a mismatch.
- Sources used by more tests are object libraries (the fixtures). An object library does not pass its objects on: a test links every fixture it uses directly.
- Every source compiles without the precompiled headers. The valgrind tree builds without them (its prelude must precede every header) and is the guard of missing includes.

## Kernels of the renderer

`Pdf4QtGraphicsKernel` compiles [pdfgraphicskernel_impl.cpp](../Pdf4QtGraphicsKernel/pdfgraphicskernel_impl.cpp) once for each instruction set as an object library with its own flags and name of the class; `PDFGraphicsKernel::get()` chooses the widest set of the processor, the variable `PDF4QT_GRAPHICS_KERNEL` (`sse2`, `avx2`, `avx512`) forces another one. The core takes the kernels only by `PDFGraphicsKernelAccess::get()`, which writes the chosen set to the log. The scalar set is built only with `PDF4QT_BUILD_TESTS`; it checks the rules of the rows (aligned, a written row overlaps no other one) in every build, the other sets only in a build without `NDEBUG` (Debug, but also an empty `CMAKE_BUILD_TYPE`: a package is built as Release). All sets and compilers give the same bits (`UnitTestsGraphicsKernel --print-digests` of two builds).

- **The risk is a function of a higher set that runs on every processor:** the program then ends on older computers only. So the link-time optimization is off in the properties and in the last flags, the headers have no code, the kernels include no header of the standard library, and MSVC gets `/OPT:NOICF`, `/Gy-` and `/Zc:inline` (else the inlined helpers stay in the objects as shared functions).
- **The gate** [graphics_kernel_code.py](../UnitTests/graphics_kernel_code.py) reads the objects, the finished library and the report of the vectorization; its input `graphics_kernel_code_<configuration>.ini` is written into the build tree. It is in the tests, `ci.yml` runs them, the workflows of the packages run it with `--mixing-only`. A debug or instrumented build leaves out the vectorization and says so.
- **A new kernel:** the row in the table with its formula, a simple loop, the name in `KERNELS` of the gate, an item of `createKernels` in the test. When a compiler does not vectorize it: values used more times go to local constants; a row computed in more steps goes by blocks of 64 pixels through pointers to the block; no minimum and multiplication of integers (MSVC adds a second loop with SSE4.1 under a run-time test).
- GCC needs `-fno-trapping-math` (GCC 13 does not vectorize more minimums and maximums without it) and `-ffp-contract=off` (else other bits).

## moc and autogen

- The moc of a library header with `Q_OBJECT` / `Q_GADGET` / `Q_NAMESPACE` is compiled in its own .cpp (`#include "moc_<name>.cpp"` as its last line), not in the one big `mocs_compilation.cpp` of the target; a header without a .cpp stays there.
- `CMAKE_AUTOGEN_ORIGIN_DEPENDS` is OFF: the autogen of a target does not wait for the link of its libraries, so a file generated by another target, which moc / uic / rcc of a target reads, is named in its `AUTOGEN_TARGET_DEPENDS`.

## Packages of Windows

The install rules (the root `CMakeLists.txt`) make one folder, `<prefix>/usr/bin`; the MSI, the MSIX and the ZIP are made from it, none of them has a list of files of its own.

- MSI: `<build tree>/WixInstaller/createInstaller.ps1` after `cmake --install` (WiX Toolset 3.14; `PDF4QT_INSTALL_PREPARE_WIX_INSTALLER`). `GenerateFiles.cmake` writes a component for each installed file with a GUID derived from its path, `Product.wxs.in` holds the product, the shortcut and the types of files. The package is 64-bit; the versions to 1.7.2 were 32-bit packages, so no GUID of a component is taken over from them, only the UpgradeCode.
- MSIX: `AppxManifest.xml.in`. The `Application Id` is still `Pdf4QtEditor` and the association of PDF files is still called `.pdf`: pinned tiles and the default application of the users are stored by them.
- [WixInstaller/check_package.py](../WixInstaller/check_package.py) checks the folder (imports of all libraries, plugins, license texts, no library that nobody loads, no debug build) and that a package has exactly the files of the folder. A new library of vcpkg, which is not needed, is left out by the regular expression at `VCPKG_INSTALLED_DIR` in the root `CMakeLists.txt`.
- License texts: [3rdparty_licenses/collect_licenses.py](../3rdparty_licenses/collect_licenses.py) collects them from vcpkg and from the sources of Qt; run it after an update of them.
- Types of files: `.pdfasm` and `.ocrproj` belong to PDF4QT, for `.pdf` it only offers itself (`Capabilities`, `OpenWithProgids`). The names of the types (`JakubMelka.*`) never change. The application sets no AppUserModelID: the taskbar groups its windows by the path of `PDF4QT.exe` or by the identity of the MSIX package.
- Manifests of the programs: `Pdf4QtApp/app.manifest`, `PdfTool/PdfTool.manifest` (Windows 10 / 11, long paths, for PDF4QT Common Controls 6 and the DPI awareness, which Qt sets too). They hold also in the MSIX package, `AppxManifest.xml.in` has no such entries. No `activeCodePage`: the printer drivers in the process expect the code page of the system.
- Icon: the sources are in [logo](../logo/README.md); Windows uses the finished `Pdf4QtApp/app-icon.ico`, the target `app_icons` makes the PNG pictures of the packages ([AppIconGenerator/CMakeLists.txt](../AppIconGenerator/CMakeLists.txt)).

## Translations

`.ts` files in `translations/` are regenerated by the target `PDF4QT_lupdate` and normalized to CRLF by [cmake/NormalizeTsLineEndings.cmake](../cmake/NormalizeTsLineEndings.cmake); never edited by hand. The merged `.qm` files are built by `release_translations`.

## Linux packages

| Package | Made by |
| --- | --- |
| AppImage | `.github/workflows/LinuxAppImage.yml`: vcpkg build, `cmake --install`, `linuxdeployqt` |
| Flatpak | `Flatpak/io.github.JakubMelka.Pdf4qt.json`, `LinuxFlatpak.yml`; the reasons of the permissions are in `Flatpak/flatpakinfo.txt`. Flathub has its own copy of the manifest |

- [cmake/CheckLinuxPackage.cmake](../cmake/CheckLinuxPackage.cmake) checks a finished package: programs, libraries, translations, OCR models, license texts, plugins of Qt, and by `ldd` that every library is found. The Linux workflows run it. A new library or plugin the application needs is added to its lists.
- Without vcpkg the application links the SQLite of the system (at least 3.36).
- SANE is loaded at run time from the system; only the Flatpak carries its own (`sane-backends`, `sane-airscan`), because the sandbox does not see the drivers of the host.
- The file types `application/x-pdf-assembly` (`.pdfasm`) and `application/x-ocr-project` (`.ocrproj`) are in `Desktop/io.github.JakubMelka.Pdf4qt.mime.xml`. The AppImage registers nothing by itself; a tool such as AppImageLauncher does it.
