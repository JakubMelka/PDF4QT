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

# The connection to the scanners of Scan to PDF (GUI_overhaul/newapp_tools_scan.md 6.1). A separate shared library, as
# Pdf4QtSpeech: only this library uses the headers of WIA (Windows) and SANE (Linux), each only in its .cpp. The library
# is always built; without a backend (PDF4QT_ENABLE_SCANNER=OFF, no headers of SANE, macOS) the tool says that this
# build cannot scan.
find_package(Qt6 REQUIRED COMPONENTS Core Gui)

add_library(Pdf4QtScanner SHARED
    pdfscannertypes.h
    pdfscannertypes.cpp
    pdfscannerbackend.h
    pdfscannerbackend.cpp
    pdfscannerservice.h
    pdfscannerservice.cpp
)

include(GenerateExportHeader)

GENERATE_EXPORT_HEADER(Pdf4QtScanner
                       EXPORT_MACRO_NAME
                       PDF4QTSCANNERSHARED_EXPORT
                       EXPORT_FILE_NAME "${CMAKE_BINARY_DIR}/${INSTALL_INCLUDEDIR}/pdf4qtscanner_export.h")

target_link_libraries(Pdf4QtScanner PUBLIC Pdf4QtLibCore PRIVATE Qt6::Core Qt6::Gui)
target_include_directories(Pdf4QtScanner INTERFACE ${CMAKE_CURRENT_SOURCE_DIR})
target_include_directories(Pdf4QtScanner PUBLIC ${CMAKE_BINARY_DIR}/${INSTALL_INCLUDEDIR})

if(PDF4QT_SCANNER_BACKEND STREQUAL "WIA")
    # WIA 2.0 is a part of Windows since Vista; the interfaces are called directly (COM), no other package
    target_sources(Pdf4QtScanner PRIVATE pdfwiascanner.h pdfwiascanner.cpp)
    target_link_libraries(Pdf4QtScanner PRIVATE wiaguid ole32 oleaut32)
    target_compile_definitions(Pdf4QtScanner PRIVATE PDF4QT_SCANNER_WIA)
elseif(PDF4QT_SCANNER_BACKEND STREQUAL "SANE")
    # Only the header: libsane.so.1 of the system is loaded at run time, so the application starts without it and an
    # AppImage does not carry a library, which does not match the drivers of the system
    target_sources(Pdf4QtScanner PRIVATE pdfsanelibrary.h pdfsanescanner.h pdfsanescanner.cpp)
    target_include_directories(Pdf4QtScanner PRIVATE ${SANE_INCLUDE_DIR})
    target_compile_definitions(Pdf4QtScanner PRIVATE PDF4QT_SCANNER_SANE)
endif()

set_target_properties(Pdf4QtScanner PROPERTIES VERSION ${PDF4QT_VERSION} SOVERSION ${PDF4QT_VERSION}
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR})

install(TARGETS Pdf4QtScanner RUNTIME DESTINATION ${PDF4QT_INSTALL_BIN_DIR} LIBRARY DESTINATION ${PDF4QT_INSTALL_LIB_DIR})
