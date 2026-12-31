# CMakeLists.txt | CMakeLists.txt | rev 1.8.0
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

cmake_minimum_required(VERSION 3.16)

set(PDF4QT_VERSION 1.7.2.0)
message(STATUS "Build type - CMAKE_BUILD_TYPE: ${CMAKE_BUILD_TYPE}")

project(PDF4QT VERSION ${PDF4QT_VERSION} LANGUAGES CXX)

message("VCPKG Enabled: " ${VCPKG_TOOLCHAIN})

option(PDF4QT_INSTALL_DEPENDENCIES "Install dependencies" ${VCPKG_TOOLCHAIN})
option(PDF4QT_INSTALL_QT_DEPENDENCIES "Install Qt dependencies" ${VCPKG_TOOLCHAIN})
option(PDF4QT_INSTALL_INCLUDE "Install include headers" ON)

add_compile_definitions(PDF4QT_PROJECT_VERSION="${PDF4QT_VERSION}")
add_compile_definitions(QT_NO_EMIT)

if(WIN32 AND MSVC)
    option(PDF4QT_INSTALL_MSVC_REDISTRIBUTABLE "Install MSVC redistributable package" ON)
    option(PDF4QT_INSTALL_PREPARE_WIX_INSTALLER "Prepare Wix installer for Windows" ON)
endif()

option(PDF4QT_BUILD_ONLY_CORE_LIBRARY "Build only core library" OFF)
option(PDF4QT_READER_ONLY "Build the standalone PDF reader without the editor or its services" OFF)
option(PDF4QT_BUILD_TESTS "Build UnitTests" ON)
option(PDF4QT_BUILD_EXTRAS "Build PdfTool, the Fluent gallery, the JBIG2 viewer and generators" ON)
set(_optional_services_default ON)
if(PDF4QT_UCRT64_ROOT)
    set(_optional_services_default OFF)
endif()
option(PDF4QT_ENABLE_SPEECH "Build Read Aloud and Create Audio Book with Qt TextToSpeech and Multimedia" ${_optional_services_default})
option(PDF4QT_ENABLE_MCP "Build the MCP server and the AI page" ${_optional_services_default})
option(PDF4QT_ENABLE_PRINTER_PROPERTIES "Use private Qt headers for Windows printer properties" ON)
option(PDF4QT_ENABLE_COVERAGE "Instrument the code for the source based code coverage of clang (llvm-cov)" OFF)
option(PDF4QT_ENABLE_VALGRIND_ANNOTATIONS "Annotate the hand-offs between threads and QMutex for valgrind helgrind / drd (needs the headers of valgrind, Linux)" OFF)
option(PDF4QT_ENABLE_MSVC_ASAN "Instrument the code of PDF4QT by the AddressSanitizer of MSVC (cl, single-configuration generator, Release or RelWithDebInfo; a separate build tree for the tests)" OFF)
option(PDF4QT_ENABLE_OCR "Build the OCR support with the Tesseract engine (requires Tesseract and Leptonica)" ON)
option(PDF4QT_OCR_REQUIRED "Release gate of the OCR support: fail the configuration instead of disabling OCR silently when the Tesseract engine is not found, when a built-in language model declared by a manifest (ocr/tesseract/<profile>/manifest.json) has no archive or is not extracted, or when a runtime library of the engine is missing in the installer. Turn it on for the distributed builds, which must ship the OCR engine and the declared built-in model set (OPS-01, LANG-01, LANG-02)" OFF)
option(PDF4QT_ENABLE_SCANNER "Build the scanning of Scan to PDF (WIA 2.0 on Windows, SANE on Linux - needs the header sane/sane.h)" ON)
option(PDF4QT_SCANNER_REQUIRED "Release gate of the scanning: fail the configuration instead of a build without the scanning, when the header of SANE is not found or the system has no scanning" OFF)

if(PDF4QT_READER_ONLY)
    if(PDF4QT_BUILD_ONLY_CORE_LIBRARY)
        message(FATAL_ERROR "Select either PDF4QT_READER_ONLY or PDF4QT_BUILD_ONLY_CORE_LIBRARY.")
    endif()
    # Keep cached editor preferences intact when switching between profiles.
    foreach(_feature OCR SCANNER SPEECH MCP PRINTER_PROPERTIES)
        set(PDF4QT_ENABLE_${_feature} OFF)
    endforeach()
    set(PDF4QT_BUILD_EXTRAS OFF)
    set(PDF4QT_INSTALL_INCLUDE OFF)
    message(STATUS "Building the standalone PDF4QT reader")
endif()

set(PDF4QT_QT_ROOT "" CACHE PATH "Qt root directory")

if(VCPKG_TOOLCHAIN AND CMAKE_INSTALL_PREFIX_INITIALIZED_TO_DEFAULT)
  set(CMAKE_INSTALL_PREFIX ${CMAKE_BINARY_DIR}/install CACHE PATH "Installation directory" FORCE)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(GNUInstallDirs)

if(PDF4QT_UCRT64_ROOT)
    include(CheckCXXSourceCompiles)
    check_cxx_source_compiles([[
        #include <_mingw.h>
        #if !defined(_UCRT) || !defined(__MINGW64__) || !defined(__x86_64__)
        #error Expected a 64-bit MinGW-w64 compiler targeting UCRT
        #endif
        int main() { return 0; }
    ]] PDF4QT_HAS_UCRT64)
    if(NOT PDF4QT_HAS_UCRT64)
        message(FATAL_ERROR "Use an x86_64 MinGW-w64 compiler built for UCRT and a fresh build directory.")
    endif()
endif()

find_package(Qt6 REQUIRED COMPONENTS Core LinguistTools)

if(PDF4QT_READER_ONLY)
    find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets Xml PrintSupport Concurrent)
elseif(PDF4QT_BUILD_ONLY_CORE_LIBRARY)
    find_package(Qt6 REQUIRED COMPONENTS Core Gui Svg Xml Network)
else()
    find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets Svg Xml PrintSupport Concurrent Network)
    if(PDF4QT_ENABLE_SPEECH)
        find_package(Qt6 REQUIRED COMPONENTS TextToSpeech)
    endif()
endif()

if(PDF4QT_BUILD_TESTS)
    find_package(Qt6 REQUIRED COMPONENTS Test)
endif()

qt_standard_project_setup(I18N_TRANSLATED_LANGUAGES en de cs es ko zh_CN zh_TW fr tr ru it)

find_package(OpenSSL 3.0 REQUIRED)
find_package(ZLIB REQUIRED)
find_package(Freetype REQUIRED)
find_package(OpenJPEG CONFIG REQUIRED)
find_package(JPEG REQUIRED)
if(NOT PDF4QT_READER_ONLY)
    find_package(PNG REQUIRED)
endif()
find_package(blend2d CONFIG REQUIRED)
find_package(Clipper2 CONFIG REQUIRED)

if(PDF4QT_ENABLE_OCR)
    find_package(Tesseract CONFIG QUIET)
    set(_ocr_problem "")
    if(NOT Tesseract_FOUND OR NOT TARGET Tesseract::libtesseract)
        set(_ocr_problem "Install Tesseract with its CMake target Tesseract::libtesseract.")
    else()
        # MSYS2 exports the OpenMP dependency without importing its C++ target.
        get_target_property(_tesseract_links Tesseract::libtesseract INTERFACE_LINK_LIBRARIES)
        if(_tesseract_links MATCHES "OpenMP::OpenMP_CXX" AND NOT TARGET OpenMP::OpenMP_CXX)
            find_package(OpenMP QUIET COMPONENTS CXX)
            if(NOT TARGET OpenMP::OpenMP_CXX)
                set(_ocr_problem "This Tesseract package requires OpenMP::OpenMP_CXX. Use a C++ compiler with OpenMP support or a Tesseract build without OpenMP.")
            endif()
        endif()
    endif()
    if(_ocr_problem)
        if(PDF4QT_OCR_REQUIRED)
            message(FATAL_ERROR "OCR is required. ${_ocr_problem} To omit OCR, set PDF4QT_ENABLE_OCR and PDF4QT_OCR_REQUIRED to OFF.")
        endif()
        message(WARNING "OCR disabled. ${_ocr_problem}")
        set(PDF4QT_ENABLE_OCR OFF)
    endif()
elseif(PDF4QT_OCR_REQUIRED)
    message(FATAL_ERROR "PDF4QT_OCR_REQUIRED is ON, but the OCR support is turned off by PDF4QT_ENABLE_OCR=OFF.")
endif()

# The scanning of Scan to PDF: the backend of the system, empty = the build cannot scan (the tool says so)
set(PDF4QT_SCANNER_BACKEND "")
if(PDF4QT_ENABLE_SCANNER AND NOT PDF4QT_BUILD_ONLY_CORE_LIBRARY)
    if(MINGW)
        # Some MinGW-w64 releases provide wia.h but lack the WIA 2.0 transfer API.
        include(CheckCXXSourceCompiles)
        check_cxx_source_compiles([[
            #include <windows.h>
            #include <sti.h>
            #include <wia.h>
            #include <wrl/client.h>
            int main()
            {
                Microsoft::WRL::ComPtr<IWiaTransfer> transfer;
                static_assert(sizeof(IWiaAppErrorHandler) > 0);
                return WIA_IPS_DOCUMENT_HANDLING_SELECT;
            }
        ]] PDF4QT_HAS_WIA_TRANSFER)
        if(PDF4QT_HAS_WIA_TRANSFER)
            set(PDF4QT_SCANNER_BACKEND "WIA")
        endif()
    elseif(WIN32)
        set(PDF4QT_SCANNER_BACKEND "WIA")
    elseif(UNIX AND NOT APPLE)
        find_path(SANE_INCLUDE_DIR sane/sane.h)
        if(SANE_INCLUDE_DIR)
            set(PDF4QT_SCANNER_BACKEND "SANE")
        endif()
    endif()
    if(NOT PDF4QT_SCANNER_BACKEND)
        if(MINGW)
            set(PDF4QT_SCANNER_REASON "the Windows SDK lacks WIA 2.0 transfer or WRL support")
        else()
            set(PDF4QT_SCANNER_REASON "the header sane/sane.h was not found (package libsane-dev), or the system has no scanning")
        endif()
        if(PDF4QT_SCANNER_REQUIRED)
            message(FATAL_ERROR "Scan to PDF is required but ${PDF4QT_SCANNER_REASON}.")
        endif()
        message(WARNING "Scan to PDF is disabled because ${PDF4QT_SCANNER_REASON}. Set PDF4QT_ENABLE_SCANNER=OFF to build without it.")
    endif()
elseif(PDF4QT_SCANNER_REQUIRED)
    message(FATAL_ERROR "PDF4QT_SCANNER_REQUIRED is ON, but the scanning is not built (PDF4QT_ENABLE_SCANNER=OFF or PDF4QT_BUILD_ONLY_CORE_LIBRARY=ON).")
endif()
if(PDF4QT_SCANNER_BACKEND)
    message(STATUS "Scan to PDF: scanners by ${PDF4QT_SCANNER_BACKEND}")
endif()

# Severity of a problem of the distributed OCR data: a release build must not ship an incomplete OCR
if(PDF4QT_OCR_REQUIRED)
    set(PDF4QT_OCR_PROBLEM_SEVERITY FATAL_ERROR)
else()
    set(PDF4QT_OCR_PROBLEM_SEVERITY WARNING)
endif()

if(VCPKG_TOOLCHAIN)
    find_package(lcms2 REQUIRED)
    set(LCMS2_LIBRARIES lcms2::lcms2 CACHE INTERNAL "LCMS2 libraries")
else() # lcms usually doesn't provide a config file
    find_library(LCMS2_LIBRARIES lcms2 REQUIRED)
endif()

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTORCC ON)

# The moc / uic / rcc of a target (its <target>_autogen) do not wait for the link of the
# libraries of the target (AUTOGEN_ORIGIN_DEPENDS ON would hold the whole Pdf4QtLibApp and
# every test behind the link of their libraries). The inputs of every autogen are files
# of the source tree or of the configuration (export headers, config.h); no autogen reads
# a file generated by the build of another target. A file generated by another target
# needed by the moc / uic / rcc of a target is named by AUTOGEN_TARGET_DEPENDS of that
# target. The objects still wait for the autogen of the libraries they link (the ui_*.h
# and the moc files of a library are generated before its users are compiled).
set(CMAKE_AUTOGEN_ORIGIN_DEPENDS OFF)

set(CMAKE_AUTORCC_OPTIONS "--threshold;0;--compress;9")

if (MSVC)
    add_compile_options(/bigobj /W4 /wd5054 /wd4127 /wd4702)
    if(CMAKE_GENERATOR MATCHES "Visual Studio")
        # MSBuild runs in parallel only whole projects, the sources of one project are compiled in parallel by
        # /MP. The two together would start up to (projects x processors) compilers; the scheduler of MultiToolTask
        # keeps one limit (the number of the processors) for all projects. Ninja needs none of this.
        add_compile_options(/MP)
        list(APPEND CMAKE_VS_GLOBALS "UseMultiToolTask=true" "EnforceProcessCountAcrossBuilds=true")
    endif()
endif()

if(PDF4QT_ENABLE_MSVC_ASAN)
    if(NOT CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
        message(FATAL_ERROR "PDF4QT_ENABLE_MSVC_ASAN needs the MSVC compiler cl (now: ${CMAKE_CXX_COMPILER_ID}). Linux uses the ASan + UBSan tree of arch/checks.md.")
    endif()
    get_property(PDF4QT_MULTI_CONFIG GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
    string(TOUPPER "${CMAKE_BUILD_TYPE}" PDF4QT_BUILD_TYPE_UPPER)
    if(PDF4QT_MULTI_CONFIG OR NOT PDF4QT_BUILD_TYPE_UPPER MATCHES "^(RELEASE|RELWITHDEBINFO)$")
        message(FATAL_ERROR "PDF4QT_ENABLE_MSVC_ASAN needs a single-configuration generator (Ninja) with CMAKE_BUILD_TYPE Release or RelWithDebInfo (now: '${CMAKE_BUILD_TYPE}', generator ${CMAKE_GENERATOR}). The option is made for the optimized test trees only: the Debug flags (/Zi, /Od, /RTC1) and the debug libraries are not adapted to ASan.")
    endif()

    # AddressSanitizer of MSVC, only the code of PDF4QT is instrumented (Qt and vcpkg are not,
    # the allocator of the CRT is intercepted in the whole process):
    # - _DISABLE_STL_ANNOTATION: the static libraries of vcpkg (Clipper2) are compiled without
    #   ASan; the annotations of the containers of the STL (vector, string, optional) would fail
    #   the link by a mismatch of #pragma detect_mismatch (LNK2038) and report false
    #   container overflows of the containers passed between the modules
    # - /Z7: debug information in the objects (symbolized stacks, no contention of the parallel
    #   compilers for one PDB, no warning C5072 of ASan without debug information)
    # - /Ob1: less inlining, readable stacks
    # - /DEBUG /INCREMENTAL:NO: PDB for the symbolizer, incremental link is incompatible with ASan
    # The runtime libraries of ASan are linked by /INFERASANLIBS of the objects.
    add_compile_options(/fsanitize=address)
    add_compile_definitions(_DISABLE_STL_ANNOTATION)

    # The default flags are replaced (not overridden by later flags: warning D9025). /Zi is in the
    # default flags because CMP0141 is OLD (cmake_minimum_required 3.16), so it is edited here;
    # CMAKE_MSVC_DEBUG_INFORMATION_FORMAT would have no effect
    get_property(PDF4QT_ENABLED_LANGUAGES GLOBAL PROPERTY ENABLED_LANGUAGES)
    foreach(PDF4QT_CONFIG RELEASE RELWITHDEBINFO)
        foreach(PDF4QT_LANGUAGE C CXX)
            if(PDF4QT_LANGUAGE IN_LIST PDF4QT_ENABLED_LANGUAGES)
                set(PDF4QT_FLAGS "${CMAKE_${PDF4QT_LANGUAGE}_FLAGS_${PDF4QT_CONFIG}}")
                string(REGEX REPLACE "[/-]Ob[23]" "/Ob1" PDF4QT_FLAGS "${PDF4QT_FLAGS}")
                string(REGEX REPLACE "[/-]Z[iI]" "/Z7" PDF4QT_FLAGS "${PDF4QT_FLAGS}")
                if(NOT PDF4QT_FLAGS MATCHES "[/-]Ob1")
                    string(APPEND PDF4QT_FLAGS " /Ob1")
                endif()
                if(NOT PDF4QT_FLAGS MATCHES "[/-]Z7")
                    string(APPEND PDF4QT_FLAGS " /Z7")
                endif()
                set(CMAKE_${PDF4QT_LANGUAGE}_FLAGS_${PDF4QT_CONFIG} "${PDF4QT_FLAGS}")
            endif()
        endforeach()
        foreach(PDF4QT_TARGET_TYPE EXE SHARED MODULE)
            set(PDF4QT_FLAGS "${CMAKE_${PDF4QT_TARGET_TYPE}_LINKER_FLAGS_${PDF4QT_CONFIG}}")
            string(REGEX REPLACE "[/-][Ii][Nn][Cc][Rr][Ee][Mm][Ee][Nn][Tt][Aa][Ll](:[Yy][Ee][Ss])?( |$)" "/INCREMENTAL:NO\\2" PDF4QT_FLAGS "${PDF4QT_FLAGS}")
            if(NOT PDF4QT_FLAGS MATCHES "[/-][Ii][Nn][Cc][Rr][Ee][Mm][Ee][Nn][Tt][Aa][Ll]:[Nn][Oo]")
                string(APPEND PDF4QT_FLAGS " /INCREMENTAL:NO")
            endif()
            if(NOT PDF4QT_FLAGS MATCHES "[/-][Dd][Ee][Bb][Uu][Gg]")
                string(APPEND PDF4QT_FLAGS " /DEBUG")
            endif()
            set(CMAKE_${PDF4QT_TARGET_TYPE}_LINKER_FLAGS_${PDF4QT_CONFIG} "${PDF4QT_FLAGS}")
        endforeach()
    endforeach()
endif()

if(PDF4QT_ENABLE_COVERAGE)
    if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        message(FATAL_ERROR "The code coverage requires the clang compiler (clang or clang-cl).")
    endif()

    # Source based code coverage of clang - the profile is written by the instrumented
    # binaries when they exit, see the file named by the environment variable
    # LLVM_PROFILE_FILE. The profile runtime is linked automatically by the driver, but
    # the MSVC linker does not know its directory, so it is added explicitly.
    # The MC/DC coverage needs the conditions of the decisions instrumented as well
    add_compile_options(-fprofile-instr-generate -fcoverage-mapping -fcoverage-mcdc)

    if(MSVC)
        execute_process(COMMAND ${CMAKE_CXX_COMPILER} /clang:-print-resource-dir
                        OUTPUT_VARIABLE PDF4QT_CLANG_RESOURCE_DIR
                        OUTPUT_STRIP_TRAILING_WHITESPACE)
        link_directories("${PDF4QT_CLANG_RESOURCE_DIR}/lib/windows")
    else()
        add_link_options(-fprofile-instr-generate)
    endif()
endif()

if(PDF4QT_ENABLE_VALGRIND_ANNOTATIONS)
    # Client requests of valgrind helgrind / drd in PDFThreadAnnotations and in the
    # QMutex / QReadWriteLock of Qt (Pdf4QtLibCore/threadannotations/QtCore/qtsan_impl.h
    # replaces the hooks of ThreadSanitizer of Qt), see pdfthreadannotations.h
    find_path(PDF4QT_VALGRIND_INCLUDE_DIR valgrind/helgrind.h)
    if(NOT PDF4QT_VALGRIND_INCLUDE_DIR)
        message(FATAL_ERROR "PDF4QT_ENABLE_VALGRIND_ANNOTATIONS needs the headers of valgrind (set PDF4QT_VALGRIND_INCLUDE_DIR to the directory containing valgrind/helgrind.h).")
    endif()
    add_compile_definitions(PDF4QT_VALGRIND_ANNOTATIONS)
    include_directories(BEFORE ${CMAKE_CURRENT_SOURCE_DIR}/Pdf4QtLibCore/threadannotations)
    include_directories(SYSTEM ${PDF4QT_VALGRIND_INCLUDE_DIR})
    # The wrappers of the hand-offs inside of Qt are in Pdf4QtLibCore: every binary of
    # PDF4QT loads it (a library using only its headers would drop it as not needed)
    if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" OR CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        add_link_options(-Wl,--no-as-needed)
        # The reference count of std::shared_ptr of libstdc++ is annotated by its hooks
        # (the release of the last reference happens after the releases of the others)
        add_compile_options("$<$<COMPILE_LANGUAGE:CXX>:SHELL:-include ${CMAKE_CURRENT_SOURCE_DIR}/Pdf4QtLibCore/threadannotations/pdf4qtvalgrindprelude.h>")
    endif()
endif()

# Precompiled headers of Qt and of the standard library (PDF4QT_ENABLE_PCH)
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/PrecompiledHeaders.cmake)

if (MINGW)
    add_compile_options("$<$<COMPILE_LANGUAGE:CXX>:-Wa,-mbig-obj>")
endif()

function(pdf4qt_add_windows_manifest target manifest)
    if(MSVC)
        target_sources(${target} PRIVATE ${manifest})
    elseif(MINGW)
        # windres embeds the manifest before linking. Rebuild the resource when the XML changes.
        set(PDF4QT_MANIFEST "${CMAKE_CURRENT_SOURCE_DIR}/${manifest}")
        set(resource "${CMAKE_CURRENT_BINARY_DIR}/${target}_manifest.rc")
        configure_file("${PROJECT_SOURCE_DIR}/cmake/WindowsManifest.rc.in" "${resource}" @ONLY)
        set_property(SOURCE "${resource}" PROPERTY OBJECT_DEPENDS "${PDF4QT_MANIFEST}")
        target_sources(${target} PRIVATE "${resource}")
    endif()
endfunction()

if (UNIX AND NOT APPLE AND CMAKE_COMPILER_IS_GNUCXX)
    set(LINUX_GCC ON)
endif()

if (UNIX AND NOT APPLE)
    set(PDF4QT_LINUX ON)
endif()

# The symbols of the statically linked dependencies (OpenSSL, freetype, libjpeg, ... of the
# static vcpkg triplets) must not be exported from the shared libraries. An exported symbol
# interposes the same symbol of a system library loaded into the process - for example the
# system libssl loaded by the TLS backend of Qt would call the functions of our OpenSSL of
# another version and crash in the TLS handshake (issue #436).
if (PDF4QT_LINUX)
    add_link_options("LINKER:--exclude-libs,ALL")
endif()

if (LINUX_GCC)
    find_package(TBB REQUIRED)
endif()

option(PDF4QT_INSTALL_TO_USR "Install to usr directory" ${VCPKG_TOOLCHAIN})

if(PDF4QT_LINUX)
    set(PDF4QT_INSTALL_LIB_DIR_IMPL ${CMAKE_INSTALL_LIBDIR})
    set(PDF4QT_INSTALL_BIN_DIR_IMPL ${CMAKE_INSTALL_BINDIR})
else()
    set(PDF4QT_INSTALL_LIB_DIR_IMPL ${CMAKE_INSTALL_BINDIR})
    set(PDF4QT_INSTALL_BIN_DIR_IMPL ${CMAKE_INSTALL_BINDIR})
endif()

if(PDF4QT_INSTALL_TO_USR)
    set(PDF4QT_INSTALL_LIB_DIR usr/${PDF4QT_INSTALL_LIB_DIR_IMPL})
    set(PDF4QT_INSTALL_BIN_DIR usr/${PDF4QT_INSTALL_BIN_DIR_IMPL})
    set(PDF4QT_INSTALL_SHARE_DIR usr/${CMAKE_INSTALL_DATAROOTDIR})
    set(PDF4QT_INSTALL_INCLUDE_DIR usr/${CMAKE_INSTALL_INCLUDEDIR})
else()
    set(PDF4QT_INSTALL_LIB_DIR ${PDF4QT_INSTALL_LIB_DIR_IMPL})
    set(PDF4QT_INSTALL_BIN_DIR ${PDF4QT_INSTALL_BIN_DIR_IMPL})
    set(PDF4QT_INSTALL_SHARE_DIR ${CMAKE_INSTALL_DATAROOTDIR})
    set(PDF4QT_INSTALL_INCLUDE_DIR ${CMAKE_INSTALL_INCLUDEDIR})
endif()

if(PDF4QT_LINUX)
    set(PDF4QT_INSTALL_TRANS_DIR ${PDF4QT_INSTALL_SHARE_DIR}/pdf4qt/translations)
else()
    set(PDF4QT_INSTALL_TRANS_DIR ${PDF4QT_INSTALL_BIN_DIR}/translations)
endif()

# Built-in OCR data (language models of the Tesseract engine)
if(PDF4QT_LINUX)
    set(PDF4QT_INSTALL_OCR_DIR ${PDF4QT_INSTALL_SHARE_DIR}/pdf4qt/ocr)
else()
    set(PDF4QT_INSTALL_OCR_DIR ${PDF4QT_INSTALL_BIN_DIR}/ocr)
endif()

# License texts of the third-party libraries and data
if(PDF4QT_LINUX)
    set(PDF4QT_INSTALL_LICENSES_DIR ${PDF4QT_INSTALL_SHARE_DIR}/pdf4qt/licenses)
else()
    set(PDF4QT_INSTALL_LICENSES_DIR ${PDF4QT_INSTALL_BIN_DIR}/licenses)
endif()

# Relative paths are used by the config
cmake_path(RELATIVE_PATH PDF4QT_INSTALL_TRANS_DIR
           BASE_DIRECTORY "${PDF4QT_INSTALL_BIN_DIR}"
           OUTPUT_VARIABLE PDF4QT_TRANSLATIONS_RELATIVE_PATH)
cmake_path(RELATIVE_PATH PDF4QT_INSTALL_OCR_DIR
           BASE_DIRECTORY "${PDF4QT_INSTALL_BIN_DIR}"
           OUTPUT_VARIABLE PDF4QT_OCR_DATA_RELATIVE_PATH)
cmake_path(RELATIVE_PATH PDF4QT_INSTALL_LICENSES_DIR
           BASE_DIRECTORY "${PDF4QT_INSTALL_BIN_DIR}"
           OUTPUT_VARIABLE PDF4QT_LICENSES_RELATIVE_PATH)
configure_file(config.h.cmake config.h)

add_subdirectory(third_party/image-processing)
add_subdirectory(Pdf4QtLibCore)

# License texts of the third-party libraries, fonts and data, which the packages carry. They are
# copied into every build tree and installed with every configuration; the dialog Third-party
# notices shows them (Pdf4QtLibApp/sources/pages/pdfappthirdparty.cpp names the files). They are
# collected by 3rdparty_licenses/collect_licenses.py. The licenses of Tesseract, Leptonica and of
# the language models are installed with the OCR data below.
set(PDF4QT_LICENSE_FILES
    Adobe_CMap_LICENSE.txt Adobe_Core14_AFM_license.txt Adobe_Glyph_List_LICENSE.txt AsmJit_LICENSE.txt
    Blend2D_LICENSE.txt
    ImageProcessing_LICENSE.txt
    Brotli_LICENSE.txt bzip2_LICENSE.txt Clipper2_LICENSE.txt freetype_FTL.TXT
    Liberation_Fonts_LICENSE.txt libjpeg_README.txt libjpeg-turbo_LICENSE.txt libpng_LICENSE.txt
    LittleCMS_COPYING.txt Lucide_LICENSE.txt OpenJPEG_LICENSE.txt OpenSSL_license.txt Qt_LICENSE.txt
    Qt_third_party_notices.txt SQLite_LICENSE.txt Tabler_LICENSE.txt zlib_LICENSE.txt)
if(LINUX_GCC)
    list(APPEND PDF4QT_LICENSE_FILES oneTBB_LICENSE.txt)
endif()
if(PDF4QT_LINUX)
    # Qt of the AppImage has its own ICU, Qt of Windows takes the one of the system
    list(APPEND PDF4QT_LICENSE_FILES ICU_LICENSE.txt)
endif()
if(PDF4QT_ENABLE_OCR)
    list(APPEND PDF4QT_LICENSE_FILES curl_COPYING.txt giflib_COPYING.txt libarchive_COPYING.txt liblzma_COPYING.txt
         libtiff_LICENSE.txt libwebp_COPYING.txt lz4_LICENSE.txt zstd_LICENSE.txt)
endif()
install(FILES LICENSE DESTINATION ${PDF4QT_INSTALL_LICENSES_DIR} RENAME PDF4QT_LICENSE.txt)
foreach(PDF4QT_LICENSE_FILE IN LISTS PDF4QT_LICENSE_FILES)
    file(COPY ${CMAKE_CURRENT_SOURCE_DIR}/3rdparty_licenses/${PDF4QT_LICENSE_FILE} DESTINATION ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LICENSES_DIR})
    install(FILES ${CMAKE_CURRENT_SOURCE_DIR}/3rdparty_licenses/${PDF4QT_LICENSE_FILE} DESTINATION ${PDF4QT_INSTALL_LICENSES_DIR})
endforeach()

if(PDF4QT_ENABLE_OCR)
    add_subdirectory(Pdf4QtOcrTesseract)
endif()

# Built-in OCR models are stored in the repository as xz compressed archives, one
# model per archive (ocr/tesseract/<profile>/tessdata/<language>.tar.xz, script models
# in tessdata/script/<Name>.tar.xz), because a traineddata file compresses to about
# a third of its size. They are extracted into the build tree (so the applications can
# be run from the build directory) and installed from there with the applications.
# Nothing is downloaded during a build. A build without the OCR engine does not carry
# the models.
#
# The manifest ocr/tesseract/<profile>/manifest.json declares the built-in model set
# of the profile. Every model of a manifest must be distributed (LANG-02), so the
# archives are verified against the manifests and the extracted models are verified
# after the extraction. With PDF4QT_OCR_REQUIRED a problem fails the configuration.
# PDF4QT_OCR_DISTRIBUTED_FILES lists every distributed OCR data file relative to the
# OCR data directory (manifests, license texts, models); the installer is generated
# from it.
if(PDF4QT_ENABLE_OCR)
    set(PDF4QT_OCR_BUILD_DATA_DIR ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_OCR_DIR})
    set(PDF4QT_OCR_DISTRIBUTED_FILES "")
    set(PDF4QT_OCR_MISSING_ARCHIVES "")
    set(PDF4QT_OCR_MODELS_WITHOUT_ARCHIVE "")

    file(GLOB PDF4QT_OCR_MANIFESTS ${CMAKE_CURRENT_SOURCE_DIR}/ocr/tesseract/*/manifest.json)
    list(SORT PDF4QT_OCR_MANIFESTS)
    if(NOT PDF4QT_OCR_MANIFESTS)
        message(${PDF4QT_OCR_PROBLEM_SEVERITY} "No manifest of a built-in OCR model set was found in ocr/tesseract/<profile>/manifest.json. OCR will work only with downloaded or imported languages.")
    endif()

    foreach(PDF4QT_OCR_MANIFEST IN LISTS PDF4QT_OCR_MANIFESTS)
        cmake_path(GET PDF4QT_OCR_MANIFEST PARENT_PATH PDF4QT_OCR_PROFILE_DIR)
        cmake_path(GET PDF4QT_OCR_PROFILE_DIR FILENAME PDF4QT_OCR_PROFILE)
        file(READ ${PDF4QT_OCR_MANIFEST} PDF4QT_OCR_MANIFEST_JSON)
        list(APPEND PDF4QT_OCR_DISTRIBUTED_FILES tesseract/${PDF4QT_OCR_PROFILE}/manifest.json)

        # License of the model set (the license of the models is not the license of the engine)
        string(JSON PDF4QT_OCR_LICENSE_FILE ERROR_VARIABLE PDF4QT_OCR_JSON_ERROR GET "${PDF4QT_OCR_MANIFEST_JSON}" licenseFile)
        if(PDF4QT_OCR_JSON_ERROR OR NOT EXISTS ${PDF4QT_OCR_PROFILE_DIR}/${PDF4QT_OCR_LICENSE_FILE})
            message(${PDF4QT_OCR_PROBLEM_SEVERITY} "The manifest ocr/tesseract/${PDF4QT_OCR_PROFILE}/manifest.json does not declare an existing license file of the built-in models (licenseFile).")
        else()
            list(APPEND PDF4QT_OCR_DISTRIBUTED_FILES tesseract/${PDF4QT_OCR_PROFILE}/${PDF4QT_OCR_LICENSE_FILE})
        endif()

        string(JSON PDF4QT_OCR_MODEL_COUNT ERROR_VARIABLE PDF4QT_OCR_JSON_ERROR LENGTH "${PDF4QT_OCR_MANIFEST_JSON}" models)
        if(PDF4QT_OCR_JSON_ERROR)
            message(FATAL_ERROR "The manifest ocr/tesseract/${PDF4QT_OCR_PROFILE}/manifest.json has no list of models: ${PDF4QT_OCR_JSON_ERROR}")
        endif()
        if(PDF4QT_OCR_MODEL_COUNT GREATER 0)
            math(EXPR PDF4QT_OCR_LAST_MODEL_INDEX "${PDF4QT_OCR_MODEL_COUNT} - 1")
            foreach(PDF4QT_OCR_MODEL_INDEX RANGE ${PDF4QT_OCR_LAST_MODEL_INDEX})
                string(JSON PDF4QT_OCR_LANGUAGE GET "${PDF4QT_OCR_MANIFEST_JSON}" models ${PDF4QT_OCR_MODEL_INDEX} language)
                string(JSON PDF4QT_OCR_MODEL_FILE_NAME ERROR_VARIABLE PDF4QT_OCR_JSON_ERROR GET "${PDF4QT_OCR_MANIFEST_JSON}" models ${PDF4QT_OCR_MODEL_INDEX} fileName)
                if(PDF4QT_OCR_JSON_ERROR)
                    set(PDF4QT_OCR_MODEL_FILE_NAME ${PDF4QT_OCR_LANGUAGE}.traineddata)
                endif()

                # Language "ces" -> tessdata/ces.tar.xz, language "script/Latin" -> tessdata/script/Latin.tar.xz
                set(PDF4QT_OCR_MODEL tesseract/${PDF4QT_OCR_PROFILE}/tessdata/${PDF4QT_OCR_MODEL_FILE_NAME})
                set(PDF4QT_OCR_ARCHIVE tesseract/${PDF4QT_OCR_PROFILE}/tessdata/${PDF4QT_OCR_LANGUAGE}.tar.xz)
                list(APPEND PDF4QT_OCR_DISTRIBUTED_FILES ${PDF4QT_OCR_MODEL})
                if(NOT EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/ocr/${PDF4QT_OCR_ARCHIVE})
                    list(APPEND PDF4QT_OCR_MISSING_ARCHIVES ocr/${PDF4QT_OCR_ARCHIVE})
                    list(APPEND PDF4QT_OCR_MODELS_WITHOUT_ARCHIVE ${PDF4QT_OCR_MODEL})
                endif()
            endforeach()
        endif()
    endforeach()

    if(PDF4QT_OCR_MISSING_ARCHIVES)
        list(JOIN PDF4QT_OCR_MISSING_ARCHIVES "\n  " PDF4QT_OCR_MISSING_ARCHIVES_TEXT)
        message(${PDF4QT_OCR_PROBLEM_SEVERITY} "Archives of built-in OCR language models declared by the manifests are missing:\n  ${PDF4QT_OCR_MISSING_ARCHIVES_TEXT}\nThe distributed built-in model set would be incomplete. Run \"python ocr/tools/generate_catalog.py --fetch-builtin\" to restore them.")
    endif()

    file(GLOB PDF4QT_OCR_BUILTIN_ARCHIVES RELATIVE ${CMAKE_CURRENT_SOURCE_DIR}/ocr
         ${CMAKE_CURRENT_SOURCE_DIR}/ocr/tesseract/*/tessdata/*.tar.xz
         ${CMAKE_CURRENT_SOURCE_DIR}/ocr/tesseract/*/tessdata/script/*.tar.xz)
    if(NOT PDF4QT_OCR_BUILTIN_ARCHIVES)
        message(${PDF4QT_OCR_PROBLEM_SEVERITY} "Built-in OCR language models are missing in ocr/tesseract/fast/tessdata. OCR will work only with downloaded or imported languages, and the OCR tests using Tesseract will be skipped. Run \"python ocr/tools/generate_catalog.py --fetch-builtin\" to restore them.")
    endif()

    # The archives themselves are not a part of the distribution
    file(COPY ${CMAKE_CURRENT_SOURCE_DIR}/ocr/tesseract DESTINATION ${PDF4QT_OCR_BUILD_DATA_DIR}
         PATTERN "*.tar.xz" EXCLUDE)

    # A model is extracted again only when its archive has changed. The archives are
    # written with a fixed time stamp, so the time of the extracted file cannot be used.
    set(PDF4QT_OCR_STAMP_DIR ${CMAKE_BINARY_DIR}/CMakeFiles/pdf4qt_ocr_models)
    file(MAKE_DIRECTORY ${PDF4QT_OCR_STAMP_DIR})
    foreach(PDF4QT_OCR_ARCHIVE IN LISTS PDF4QT_OCR_BUILTIN_ARCHIVES)
        set(PDF4QT_OCR_ARCHIVE_FILE ${CMAKE_CURRENT_SOURCE_DIR}/ocr/${PDF4QT_OCR_ARCHIVE})
        string(REPLACE "/" "_" PDF4QT_OCR_STAMP_NAME ${PDF4QT_OCR_ARCHIVE})
        set(PDF4QT_OCR_STAMP_FILE ${PDF4QT_OCR_STAMP_DIR}/${PDF4QT_OCR_STAMP_NAME}.stamp)
        string(REPLACE ".tar.xz" ".traineddata" PDF4QT_OCR_MODEL ${PDF4QT_OCR_ARCHIVE})
        set(PDF4QT_OCR_MODEL_FILE ${PDF4QT_OCR_BUILD_DATA_DIR}/${PDF4QT_OCR_MODEL})

        if(EXISTS ${PDF4QT_OCR_MODEL_FILE} AND EXISTS ${PDF4QT_OCR_STAMP_FILE}
           AND NOT ${PDF4QT_OCR_ARCHIVE_FILE} IS_NEWER_THAN ${PDF4QT_OCR_STAMP_FILE})
            continue()
        endif()

        cmake_path(GET PDF4QT_OCR_MODEL_FILE PARENT_PATH PDF4QT_OCR_MODEL_DIR)
        file(MAKE_DIRECTORY ${PDF4QT_OCR_MODEL_DIR})
        file(ARCHIVE_EXTRACT INPUT ${PDF4QT_OCR_ARCHIVE_FILE} DESTINATION ${PDF4QT_OCR_MODEL_DIR})
        if(NOT EXISTS ${PDF4QT_OCR_MODEL_FILE})
            message(FATAL_ERROR "Archive ocr/${PDF4QT_OCR_ARCHIVE} does not hold the language model ${PDF4QT_OCR_MODEL}.")
        endif()
        file(TOUCH ${PDF4QT_OCR_STAMP_FILE})
    endforeach()

    # License texts of the distributed OCR components (OPS-02). They are installed with
    # the OCR data, the About dialog points to them.
    set(PDF4QT_OCR_LICENSE_FILES Tesseract_LICENSE.txt Leptonica_license.txt tessdata_LICENSE.txt)
    foreach(PDF4QT_OCR_LICENSE IN LISTS PDF4QT_OCR_LICENSE_FILES)
        file(COPY ${CMAKE_CURRENT_SOURCE_DIR}/3rdparty_licenses/${PDF4QT_OCR_LICENSE} DESTINATION ${PDF4QT_OCR_BUILD_DATA_DIR}/licenses)
        list(APPEND PDF4QT_OCR_DISTRIBUTED_FILES licenses/${PDF4QT_OCR_LICENSE})
    endforeach()

    # Every declared file must exist in the build tree, from where it is installed
    set(PDF4QT_OCR_MISSING_FILES "")
    foreach(PDF4QT_OCR_FILE IN LISTS PDF4QT_OCR_DISTRIBUTED_FILES)
        if(NOT EXISTS ${PDF4QT_OCR_BUILD_DATA_DIR}/${PDF4QT_OCR_FILE} AND NOT PDF4QT_OCR_FILE IN_LIST PDF4QT_OCR_MODELS_WITHOUT_ARCHIVE)
            list(APPEND PDF4QT_OCR_MISSING_FILES ${PDF4QT_OCR_FILE})
        endif()
    endforeach()
    if(PDF4QT_OCR_MISSING_FILES)
        list(JOIN PDF4QT_OCR_MISSING_FILES "\n  " PDF4QT_OCR_MISSING_FILES_TEXT)
        message(${PDF4QT_OCR_PROBLEM_SEVERITY} "Distributed OCR data files declared by the manifests are missing in ${PDF4QT_OCR_BUILD_DATA_DIR}:\n  ${PDF4QT_OCR_MISSING_FILES_TEXT}")
    endif()

    install(DIRECTORY ${PDF4QT_OCR_BUILD_DATA_DIR}/tesseract DESTINATION ${PDF4QT_INSTALL_OCR_DIR})
    install(DIRECTORY ${PDF4QT_OCR_BUILD_DATA_DIR}/licenses DESTINATION ${PDF4QT_INSTALL_OCR_DIR})
endif()

if(PDF4QT_INSTALL_INCLUDE)
    # Install public headers from Pdf4QtLibCore/include
    install(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/Pdf4QtLibCore/sources/
            DESTINATION ${PDF4QT_INSTALL_INCLUDE_DIR}/Pdf4QtLibCore
            FILES_MATCHING PATTERN "*.h"
            PATTERN "pdfcontentcommandengine.h" EXCLUDE)

    # Install generated export header
    install(FILES ${CMAKE_CURRENT_BINARY_DIR}/pdf4qtlibcore_export.h
            DESTINATION ${PDF4QT_INSTALL_INCLUDE_DIR}/Pdf4QtLibCore)

    # Install public headers from Pdf4QtLibWidgets/include
    install(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/Pdf4QtLibWidgets/sources/
            DESTINATION ${PDF4QT_INSTALL_INCLUDE_DIR}/Pdf4QtLibWidgets
            FILES_MATCHING PATTERN "*.h")

    # Install generated export header
    install(FILES ${CMAKE_CURRENT_BINARY_DIR}/pdf4qtlibwidgets_export.h
            DESTINATION ${PDF4QT_INSTALL_INCLUDE_DIR}/Pdf4QtLibWidgets)
endif()

if(PDF4QT_READER_ONLY)
    add_subdirectory(Pdf4QtLibWidgets)
    if(PDF4QT_BUILD_TESTS)
        enable_testing()
    endif()
    add_subdirectory(Pdf4QtApp)
elseif(NOT PDF4QT_BUILD_ONLY_CORE_LIBRARY)
    add_subdirectory(Pdf4QtLibFluent)
    if(PDF4QT_BUILD_EXTRAS)
        add_subdirectory(Pdf4QtFluentGallery)
    elseif(PDF4QT_BUILD_TESTS)
        # The widget tests link the gallery's page objects.
        add_subdirectory(Pdf4QtFluentGallery EXCLUDE_FROM_ALL)
    endif()
    add_subdirectory(Pdf4QtLibWidgets)
    if(PDF4QT_ENABLE_MCP)
        add_subdirectory(Pdf4QtLibMcp)
    endif()
    if(PDF4QT_ENABLE_SPEECH)
        add_subdirectory(Pdf4QtSpeech)
    endif()
    # The connection to the scanners of Scan to PDF
    add_subdirectory(Pdf4QtScanner)
    add_subdirectory(Pdf4QtLibApp)
    add_subdirectory(Pdf4QtApp)
    if(PDF4QT_BUILD_EXTRAS OR PDF4QT_BUILD_TESTS)
        # Command-line integration tests run PdfTool.
        add_subdirectory(PdfTool)
    endif()
    if(PDF4QT_BUILD_EXTRAS)
        add_subdirectory(Pdf4QtJbig2Viewer)
        add_subdirectory(PdfExampleGenerator)
        add_subdirectory(AppIconGenerator)
        add_subdirectory(WixInstaller)
    endif()
endif()

if(PDF4QT_BUILD_TESTS AND NOT PDF4QT_READER_ONLY)
    enable_testing()
    add_subdirectory(UnitTests)
endif()

# The translations belong to the applications, which are not built with the core library alone
if(NOT PDF4QT_BUILD_ONLY_CORE_LIBRARY)

qt_collect_translation_source_targets(i18n_targets)
message("CMAKE_TRANSLATION_TARGETS = " ${i18n_targets})

set(PDF4QT_TRANSLATION_TS_OUTPUT_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/translations)
set(PDF4QT_TRANSLATION_QM_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_TRANS_DIR})

message("PDF4QT_TRANSLATION_TS_OUTPUT_DIRECTORY" ${PDF4QT_TRANSLATION_TS_OUTPUT_DIRECTORY})
message("PDF4QT_TRANSLATION_QM_OUTPUT_DIRECTORY" ${PDF4QT_TRANSLATION_QM_OUTPUT_DIRECTORY})

set(_translation_targets Pdf4QtApp)
if(TARGET PdfTool)
    list(APPEND _translation_targets PdfTool)
endif()
qt_add_translations(TARGETS ${_translation_targets}
                    SOURCE_TARGETS ${i18n_targets}
                    MERGE_QT_TRANSLATIONS
                    LUPDATE_OPTIONS -no-obsolete
                    TS_OUTPUT_DIRECTORY ${PDF4QT_TRANSLATION_TS_OUTPUT_DIRECTORY}
                    QM_OUTPUT_DIRECTORY ${PDF4QT_TRANSLATION_QM_OUTPUT_DIRECTORY}
                    QM_FILES_OUTPUT_VARIABLE PDF4QT_QM_FILES)

# The new application loads the merged translation files of the folder of the
# translations (step 5); its test of the language switch reads the real files
if(TARGET UnitTestsAppSettings AND TARGET release_translations)
    add_dependencies(UnitTestsAppSettings release_translations)
endif()

if(WIN32)
    set(PDF4QT_LUPDATE_TARGET "${PROJECT_NAME}_lupdate")
    if(TARGET ${PDF4QT_LUPDATE_TARGET})
        add_custom_command(TARGET ${PDF4QT_LUPDATE_TARGET}
                           POST_BUILD
                           COMMAND ${CMAKE_COMMAND}
                                   -DTS_OUTPUT_DIRECTORY=${PDF4QT_TRANSLATION_TS_OUTPUT_DIRECTORY}
                                   -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/NormalizeTsLineEndings.cmake
                           COMMENT "Normalizing TS files to CRLF")
    endif()
endif()

endif()

message("CMAKE_PREFIX_PATH = " ${CMAKE_PREFIX_PATH})
message("CMAKE_TOOLCHAIN_FILE = " ${CMAKE_TOOLCHAIN_FILE})

configure_file(version.txt.in version.txt)

if(NOT PDF4QT_BUILD_ONLY_CORE_LIBRARY)
    install(FILES ${PDF4QT_QM_FILES}
            DESTINATION ${PDF4QT_INSTALL_TRANS_DIR})

    # The editor's MSIX manifest and desktop files also register project file types.
    if(PDF4QT_READER_ONLY)
        if(UNIX)
            install(FILES Desktop/Pdf4qtReader.desktop
                    DESTINATION ${PDF4QT_INSTALL_SHARE_DIR}/applications RENAME io.github.JakubMelka.Pdf4qt.desktop)
            install(FILES Desktop/128x128/io.github.JakubMelka.Pdf4qt.png
                    DESTINATION ${PDF4QT_INSTALL_SHARE_DIR}/icons/hicolor/128x128/apps)
        endif()
    elseif(WIN32)
        # The manifest and the pictures of the MSIX package (the MSI and the ZIP leave them out)
        foreach(PDF4QT_ICON_SIZE 44x44 50x50 150x150)
            install(FILES Desktop/${PDF4QT_ICON_SIZE}/io.github.JakubMelka.Pdf4qt.png
                    DESTINATION ${PDF4QT_INSTALL_BIN_DIR}/assets/${PDF4QT_ICON_SIZE})
        endforeach()
        configure_file(AppxManifest.xml.in AppxManifest.xml)
        install(FILES ${CMAKE_CURRENT_BINARY_DIR}/AppxManifest.xml DESTINATION ${PDF4QT_INSTALL_BIN_DIR})
    else()
        install(FILES Desktop/io.github.JakubMelka.Pdf4qt.desktop
                DESTINATION ${PDF4QT_INSTALL_SHARE_DIR}/applications)
        install(FILES logo/app-icon.svg
                DESTINATION ${PDF4QT_INSTALL_SHARE_DIR}/icons/hicolor/scalable/apps
                RENAME io.github.JakubMelka.Pdf4qt.svg)
        install(FILES Desktop/io.github.JakubMelka.Pdf4qt.appdata.xml DESTINATION ${PDF4QT_INSTALL_SHARE_DIR}/metainfo)
        # File types of the application (.pdfasm, .ocrproj); Flatpak exports only a file named by the application id
        install(FILES Desktop/io.github.JakubMelka.Pdf4qt.mime.xml
                DESTINATION ${PDF4QT_INSTALL_SHARE_DIR}/mime/packages
                RENAME io.github.JakubMelka.Pdf4qt.xml)
        install(FILES Desktop/128x128/io.github.JakubMelka.Pdf4qt.png
                DESTINATION ${PDF4QT_INSTALL_SHARE_DIR}/icons/hicolor/128x128/apps)
    endif()

endif()

if(MINGW AND PDF4QT_UCRT64_ROOT AND NOT PDF4QT_BUILD_ONLY_CORE_LIBRARY)
    include(cmake/UCRT64Deploy.cmake)
elseif(PDF4QT_INSTALL_DEPENDENCIES AND NOT PDF4QT_BUILD_ONLY_CORE_LIBRARY)
    install(DIRECTORY ${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/bin/
        RUNTIME DESTINATION ${PDF4QT_INSTALL_LIB_DIR}/
        FILES_MATCHING
        PATTERN "*.dll"
        PATTERN "*.so"
        PATTERN "*.dylib"
        # Libraries of the packages of vcpkg, which nothing of PDF4QT loads (checked by WixInstaller/check_package.py)
        REGEX "/(tbb[a-z0-9_]*|hwloc[-0-9]*|turbojpeg|spng|libwebpdecoder|libwebpdemux|brotlienc|libssl[-_a-z0-9]*)\\.dll$" EXCLUDE
    )

    if("${PDF4QT_QT_ROOT}" STREQUAL "")
        message(WARNING "Set variable PDF4QT_QT_ROOT to Qt6 root directory")
    endif()

    if(PDF4QT_INSTALL_QT_DEPENDENCIES)
        set(_qt_runtime_modules "Qt6Core|Qt6Gui|Qt6PrintSupport|Qt6Svg|Qt6Widgets|Qt6Xml|Qt6Network")
        if(PDF4QT_ENABLE_SPEECH)
            string(APPEND _qt_runtime_modules "|Qt6TextToSpeech|Qt6Multimedia")
        endif()
        install(DIRECTORY ${PDF4QT_QT_ROOT}/bin/
            RUNTIME DESTINATION ${PDF4QT_INSTALL_LIB_DIR}/
            FILES_MATCHING
            REGEX "(${_qt_runtime_modules})\\..*"
            PATTERN "Debug" EXCLUDE
            PATTERN "*.pdb" EXCLUDE
        )

        install(DIRECTORY ${PDF4QT_QT_ROOT}/plugins/platforms/
            RUNTIME DESTINATION ${PDF4QT_INSTALL_LIB_DIR}/platforms/
            FILES_MATCHING
            PATTERN "qwindows.dll"
            PATTERN "*.so"
            PATTERN "*.dylib"
            PATTERN "*.pdb" EXCLUDE
        )

        install(DIRECTORY ${PDF4QT_QT_ROOT}/plugins/iconengines/
            RUNTIME DESTINATION ${PDF4QT_INSTALL_LIB_DIR}/iconengines/
            FILES_MATCHING
            REGEX "qsvgicon\\..*"
            PATTERN "*.pdb" EXCLUDE
        )

        install(DIRECTORY ${PDF4QT_QT_ROOT}/plugins/imageformats/
            RUNTIME DESTINATION ${PDF4QT_INSTALL_LIB_DIR}/imageformats/
            FILES_MATCHING
            PATTERN "*.dll"
            PATTERN "*.so"
            PATTERN "*.dylib"
            REGEX "d\\..*" EXCLUDE
            PATTERN "*.pdb" EXCLUDE
        )

        install(DIRECTORY ${PDF4QT_QT_ROOT}/plugins/styles/
            RUNTIME DESTINATION ${PDF4QT_INSTALL_LIB_DIR}/styles/
            FILES_MATCHING
            PATTERN "*.dll"
            PATTERN "*.so"
            PATTERN "*.dylib"
            REGEX "d\\..*" EXCLUDE
            PATTERN "*.pdb" EXCLUDE
        )

        # TLS backends of Qt Network: without them, every https request (the download of the
        # OCR language models, timestamps) fails with "TLS initialization failed". Schannel
        # is the native backend of Windows (certificate store of the system). The OpenSSL
        # backend is the backend of Linux, it loads the OpenSSL of the system.
        install(DIRECTORY ${PDF4QT_QT_ROOT}/plugins/tls/
            RUNTIME DESTINATION ${PDF4QT_INSTALL_LIB_DIR}/tls/
            FILES_MATCHING
            REGEX "(qschannelbackend|qcertonlybackend)\\.dll$"
            REGEX "lib(qopensslbackend|qcertonlybackend)\\.(so|dylib)$"
            PATTERN "*.pdb" EXCLUDE
        )

        if(PDF4QT_ENABLE_SPEECH)
            # The engine mock of the tests of Qt says nothing, but the settings would offer it
            install(DIRECTORY ${PDF4QT_QT_ROOT}/plugins/texttospeech/
                RUNTIME DESTINATION ${PDF4QT_INSTALL_LIB_DIR}/texttospeech/
                FILES_MATCHING
                PATTERN "*.dll"
                PATTERN "*.so"
                PATTERN "*.dylib"
                PATTERN "*qtexttospeech_mock*" EXCLUDE
                REGEX "d\\..*" EXCLUDE
                PATTERN "*.pdb" EXCLUDE
            )
        endif()
    endif()

    if(WIN32 AND MSVC AND PDF4QT_INSTALL_MSVC_REDISTRIBUTABLE)
        if(DEFINED ENV{MSVC_REDISTRIBUTABLES_PATH})
            set(MSVC_REDISTRIBUTABLES_PATH $ENV{MSVC_REDISTRIBUTABLES_PATH})
            message(STATUS "Using existing MSVC Redistributable Package Path = ${MSVC_REDISTRIBUTABLES_PATH}")
        else()
            # The developer prompt names the runtime of its toolset; without it the default one of the
            # Visual Studio of the compiler. The number in the name of the folder is the toolset.
            file(TO_CMAKE_PATH "$ENV{VCToolsRedistDir}" MSVC_REDISTRIBUTABLES_ROOT)
            string(REGEX REPLACE "/Tools/MSVC/.*" "" MSVC_VC_DIR "${CMAKE_CXX_COMPILER}")
            set(MSVC_REDISTRIBUTABLES_VERSION_FILE "${MSVC_VC_DIR}/Auxiliary/Build/Microsoft.VCRedistVersion.default.txt")
            if(NOT MSVC_REDISTRIBUTABLES_ROOT AND EXISTS "${MSVC_REDISTRIBUTABLES_VERSION_FILE}")
                file(READ "${MSVC_REDISTRIBUTABLES_VERSION_FILE}" MSVC_REDISTRIBUTABLES_VERSION)
                string(STRIP "${MSVC_REDISTRIBUTABLES_VERSION}" MSVC_REDISTRIBUTABLES_VERSION)
                set(MSVC_REDISTRIBUTABLES_ROOT "${MSVC_VC_DIR}/Redist/MSVC/${MSVC_REDISTRIBUTABLES_VERSION}")
            endif()
            file(GLOB MSVC_REDISTRIBUTABLES_PATH "${MSVC_REDISTRIBUTABLES_ROOT}/x64/Microsoft.VC*.CRT")
            message(STATUS "MSVC Redistributable Package Path = ${MSVC_REDISTRIBUTABLES_PATH}")
        endif()

        if(MSVC_REDISTRIBUTABLES_PATH)
            install(DIRECTORY ${MSVC_REDISTRIBUTABLES_PATH}/
                RUNTIME DESTINATION ${PDF4QT_INSTALL_LIB_DIR}/
                FILES_MATCHING
                PATTERN "*.dll"
            )
        else()
            message(WARNING "The redistributable runtime of MSVC was not found, it is not installed.")
        endif()
    endif()
endif()

#macro(dump_variables)
#    message(STATUS "dump_variables------------------------------------------{")
#    get_cmake_property(_variableNames VARIABLES)
#    foreach (_variableName ${_variableNames})
#        message(STATUS "${_variableName}=${${_variableName}}")
#    endforeach()
#    message(STATUS "dump_variables------------------------------------------}")
#endmacro()
#
#dump_variables()

