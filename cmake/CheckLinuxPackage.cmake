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

# Checks the content of an installed Linux package (AppImage, Flatpak, install tree of
# the CI): the programs and all libraries of PDF4QT, the desktop file and the file
# types, the data the application looks for relative to its program (models of the text
# recognition, translations, license texts), and that every library needed by a binary
# of the package is found.
#
#   cmake -DPREFIX=<prefix> [-DBUNDLED_QT=ON] -P CheckLinuxPackage.cmake
#
# PREFIX is the folder with bin, lib and share (AppImage: AppDir/usr, Flatpak: /app).
# BUNDLED_QT=ON checks also the plugins of Qt and that Qt is taken from the package;
# LD_LIBRARY_PATH is then ignored. Without it Qt is a part of the environment.
# The script must be run from the source tree the package was built from.

cmake_minimum_required(VERSION 3.20)

if(NOT PREFIX)
    message(FATAL_ERROR "Set the variable PREFIX to the installed package.")
endif()
file(REAL_PATH "${PREFIX}" PDF4QT_PREFIX)
cmake_path(GET CMAKE_CURRENT_LIST_DIR PARENT_PATH PDF4QT_SOURCE_DIR)

set(PDF4QT_ERRORS "")

function(pdf4qt_require_file RELATIVE_PATH)
    set(PDF4QT_FILE "${PDF4QT_PREFIX}/${RELATIVE_PATH}")
    set(PDF4QT_FILE_SIZE 0)
    if(EXISTS "${PDF4QT_FILE}" AND NOT IS_DIRECTORY "${PDF4QT_FILE}")
        file(SIZE "${PDF4QT_FILE}" PDF4QT_FILE_SIZE)
    endif()
    if(PDF4QT_FILE_SIZE EQUAL 0)
        list(APPEND PDF4QT_ERRORS "Missing or empty file: ${RELATIVE_PATH}")
        set(PDF4QT_ERRORS "${PDF4QT_ERRORS}" PARENT_SCOPE)
    endif()
endfunction()

# Programs and libraries
set(PDF4QT_BINARIES bin/PDF4QT bin/PdfTool)
foreach(PDF4QT_LIBRARY Pdf4QtGraphicsKernel Pdf4QtLibCore Pdf4QtLibWidgets Pdf4QtLibFluent Pdf4QtLibMcp Pdf4QtLibApp Pdf4QtScanner Pdf4QtSpeech Pdf4QtOcrTesseract)
    list(APPEND PDF4QT_BINARIES lib/lib${PDF4QT_LIBRARY}.so)
endforeach()
foreach(PDF4QT_BINARY IN LISTS PDF4QT_BINARIES)
    pdf4qt_require_file(${PDF4QT_BINARY})
endforeach()

# Files of the desktop, the desktop file starts a program of the package
set(PDF4QT_APPLICATION_ID io.github.JakubMelka.Pdf4qt)
set(PDF4QT_DESKTOP_FILE share/applications/${PDF4QT_APPLICATION_ID}.desktop)
pdf4qt_require_file(${PDF4QT_DESKTOP_FILE})
pdf4qt_require_file(share/mime/packages/${PDF4QT_APPLICATION_ID}.xml)
pdf4qt_require_file(share/icons/hicolor/scalable/apps/${PDF4QT_APPLICATION_ID}.svg)
pdf4qt_require_file(share/icons/hicolor/128x128/apps/${PDF4QT_APPLICATION_ID}.png)
# flatpak-builder renames the file to .metainfo.xml
if(NOT EXISTS "${PDF4QT_PREFIX}/share/metainfo/${PDF4QT_APPLICATION_ID}.metainfo.xml")
    pdf4qt_require_file(share/metainfo/${PDF4QT_APPLICATION_ID}.appdata.xml)
endif()
if(EXISTS "${PDF4QT_PREFIX}/${PDF4QT_DESKTOP_FILE}")
    file(STRINGS "${PDF4QT_PREFIX}/${PDF4QT_DESKTOP_FILE}" PDF4QT_EXEC REGEX "^Exec=")
    if(NOT PDF4QT_EXEC MATCHES "^Exec=PDF4QT( |$)")
        list(APPEND PDF4QT_ERRORS "The desktop file does not start PDF4QT: ${PDF4QT_EXEC}")
    endif()
endif()

# Translations
file(GLOB PDF4QT_TS_FILES "${PDF4QT_SOURCE_DIR}/translations/*.ts")
foreach(PDF4QT_TS_FILE IN LISTS PDF4QT_TS_FILES)
    cmake_path(GET PDF4QT_TS_FILE STEM LAST_ONLY PDF4QT_TRANSLATION)
    pdf4qt_require_file(share/pdf4qt/translations/${PDF4QT_TRANSLATION}.qm)
endforeach()

# Models of the text recognition, which are declared by the manifests
file(GLOB PDF4QT_MANIFESTS RELATIVE "${PDF4QT_SOURCE_DIR}/ocr" "${PDF4QT_SOURCE_DIR}/ocr/tesseract/*/manifest.json")
if(NOT PDF4QT_MANIFESTS)
    list(APPEND PDF4QT_ERRORS "No manifest of the models of the text recognition was found in ${PDF4QT_SOURCE_DIR}/ocr")
endif()
foreach(PDF4QT_MANIFEST IN LISTS PDF4QT_MANIFESTS)
    pdf4qt_require_file(share/pdf4qt/ocr/${PDF4QT_MANIFEST})
    cmake_path(GET PDF4QT_MANIFEST PARENT_PATH PDF4QT_PROFILE)
    file(READ "${PDF4QT_SOURCE_DIR}/ocr/${PDF4QT_MANIFEST}" PDF4QT_JSON)
    string(JSON PDF4QT_LICENSE_FILE GET "${PDF4QT_JSON}" licenseFile)
    pdf4qt_require_file(share/pdf4qt/ocr/${PDF4QT_PROFILE}/${PDF4QT_LICENSE_FILE})
    string(JSON PDF4QT_MODEL_COUNT LENGTH "${PDF4QT_JSON}" models)
    math(EXPR PDF4QT_LAST_MODEL "${PDF4QT_MODEL_COUNT} - 1")
    foreach(PDF4QT_MODEL RANGE ${PDF4QT_LAST_MODEL})
        string(JSON PDF4QT_LANGUAGE GET "${PDF4QT_JSON}" models ${PDF4QT_MODEL} language)
        string(JSON PDF4QT_MODEL_FILE ERROR_VARIABLE PDF4QT_JSON_ERROR GET "${PDF4QT_JSON}" models ${PDF4QT_MODEL} fileName)
        if(PDF4QT_JSON_ERROR)
            set(PDF4QT_MODEL_FILE ${PDF4QT_LANGUAGE}.traineddata)
        endif()
        pdf4qt_require_file(share/pdf4qt/ocr/${PDF4QT_PROFILE}/tessdata/${PDF4QT_MODEL_FILE})
    endforeach()
endforeach()

# License texts, the texts of the text recognition are beside its models
file(GLOB PDF4QT_LICENSES RELATIVE "${PDF4QT_SOURCE_DIR}/3rdparty_licenses" "${PDF4QT_SOURCE_DIR}/3rdparty_licenses/*.txt" "${PDF4QT_SOURCE_DIR}/3rdparty_licenses/*.TXT")
foreach(PDF4QT_LICENSE IN LISTS PDF4QT_LICENSES)
    if(NOT EXISTS "${PDF4QT_PREFIX}/share/pdf4qt/ocr/licenses/${PDF4QT_LICENSE}")
        pdf4qt_require_file(share/pdf4qt/licenses/${PDF4QT_LICENSE})
    endif()
endforeach()

# Plugins of Qt: windows, printing, SVG icons and images, https, reading aloud
if(BUNDLED_QT)
    foreach(PDF4QT_PLUGIN
            platforms/libqxcb.so
            printsupport/libcupsprintersupport.so
            iconengines/libqsvgicon.so
            imageformats/libqsvg.so
            imageformats/libqjpeg.so
            imageformats/libqtiff.so
            imageformats/libqwebp.so
            tls/libqopensslbackend.so
            texttospeech/libqtexttospeech_speechd.so)
        pdf4qt_require_file(plugins/${PDF4QT_PLUGIN})
        list(APPEND PDF4QT_BINARIES plugins/${PDF4QT_PLUGIN})
    endforeach()

    # Not in the package (LinuxAppImage.yml): the player of Qt Multimedia, the speech engine of the tests of Qt
    file(GLOB PDF4QT_NEEDLESS RELATIVE "${PDF4QT_PREFIX}" "${PDF4QT_PREFIX}/plugins/multimedia/*.so"
         "${PDF4QT_PREFIX}/plugins/texttospeech/*mock.so" "${PDF4QT_PREFIX}/lib/libavcodec.so*")
    foreach(PDF4QT_FILE IN LISTS PDF4QT_NEEDLESS)
        list(APPEND PDF4QT_ERRORS "Needless file: ${PDF4QT_FILE}")
    endforeach()

    # The other plugins and libraries of Qt find their libraries too
    file(GLOB PDF4QT_QT_FILES RELATIVE "${PDF4QT_PREFIX}" "${PDF4QT_PREFIX}/plugins/*/*.so" "${PDF4QT_PREFIX}/lib/libQt6*.so*")
    list(APPEND PDF4QT_BINARIES ${PDF4QT_QT_FILES})
    list(REMOVE_DUPLICATES PDF4QT_BINARIES)
endif()

# Every needed library must be found; the libraries of the build environment do not count, when the package has its own
find_program(PDF4QT_LDD ldd REQUIRED)
if(BUNDLED_QT)
    unset(ENV{LD_LIBRARY_PATH})
endif()
foreach(PDF4QT_BINARY IN LISTS PDF4QT_BINARIES)
    if(NOT EXISTS "${PDF4QT_PREFIX}/${PDF4QT_BINARY}")
        continue()
    endif()
    execute_process(COMMAND "${PDF4QT_LDD}" "${PDF4QT_PREFIX}/${PDF4QT_BINARY}"
                    OUTPUT_VARIABLE PDF4QT_LDD_OUTPUT
                    ERROR_VARIABLE PDF4QT_LDD_ERROR
                    RESULT_VARIABLE PDF4QT_LDD_RESULT)
    if(NOT PDF4QT_LDD_RESULT EQUAL 0)
        list(APPEND PDF4QT_ERRORS "ldd failed on ${PDF4QT_BINARY}: ${PDF4QT_LDD_ERROR}")
        continue()
    endif()
    string(REPLACE "\n" ";" PDF4QT_LDD_LINES "${PDF4QT_LDD_OUTPUT}")
    foreach(PDF4QT_LINE IN LISTS PDF4QT_LDD_LINES)
        string(STRIP "${PDF4QT_LINE}" PDF4QT_LINE)
        if(PDF4QT_LINE MATCHES "not found")
            list(APPEND PDF4QT_ERRORS "Library of ${PDF4QT_BINARY}: ${PDF4QT_LINE}")
        elseif(BUNDLED_QT AND PDF4QT_LINE MATCHES "^libQt6[^ ]* => ([^ ]+)")
            file(REAL_PATH "${CMAKE_MATCH_1}" PDF4QT_QT_LIBRARY)
            cmake_path(IS_PREFIX PDF4QT_PREFIX "${PDF4QT_QT_LIBRARY}" PDF4QT_IS_BUNDLED)
            if(NOT PDF4QT_IS_BUNDLED)
                list(APPEND PDF4QT_ERRORS "Qt outside of the package, ${PDF4QT_BINARY}: ${PDF4QT_LINE}")
            endif()
        elseif(PDF4QT_BINARY STREQUAL "lib/libPdf4QtLibCore.so" AND PDF4QT_LINE MATCHES "^libcrypto[^ ]* => ([^ ]+)")
            # Old certificate files (.pfx) need the provider "legacy" of a shared OpenSSL (PDFPkcs12Reader): beside
            # the program, or in the folder of the OpenSSL of the system. The static one of vcpkg has it in itself.
            cmake_path(GET CMAKE_MATCH_1 PARENT_PATH PDF4QT_OPENSSL_DIR)
            if(NOT EXISTS "${PDF4QT_PREFIX}/bin/legacy.so" AND (BUNDLED_QT OR NOT EXISTS "${PDF4QT_OPENSSL_DIR}/ossl-modules/legacy.so"))
                list(APPEND PDF4QT_ERRORS "The provider legacy.so of OpenSSL is missing, ${PDF4QT_BINARY}: ${PDF4QT_LINE}")
            endif()
        endif()
    endforeach()
endforeach()

if(PDF4QT_ERRORS)
    list(REMOVE_DUPLICATES PDF4QT_ERRORS)
    list(JOIN PDF4QT_ERRORS "\n  " PDF4QT_ERRORS_TEXT)
    message(FATAL_ERROR "The package ${PDF4QT_PREFIX} is not complete:\n  ${PDF4QT_ERRORS_TEXT}")
endif()
message(STATUS "The package ${PDF4QT_PREFIX} is complete")
