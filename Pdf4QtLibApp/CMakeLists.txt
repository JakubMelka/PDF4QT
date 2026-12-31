# CMakeLists.txt | Pdf4QtLibApp/CMakeLists.txt | rev 1.8.0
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

# Library of the new application PDF4QT: the
# storage (SQLite in WAL, sources/storage), the core of the application (setting
# definitions, command registry, command line, forwarding to a running instance,
# logs, application context - sources/core) and the window shell with the router
# and the pages (sources/shell).

# SQLite of vcpkg, or the one of the system (Flatpak and the distributions build without vcpkg);
# sqlite3_serialize and sqlite3_deserialize are in the default build of SQLite since 3.36
find_package(unofficial-sqlite3 CONFIG QUIET)
if(TARGET unofficial::sqlite3::sqlite3)
    set(PDF4QT_SQLITE_TARGET unofficial::sqlite3::sqlite3)
else()
    find_package(SQLite3 3.36 REQUIRED)
    if(TARGET SQLite3::SQLite3)
        set(PDF4QT_SQLITE_TARGET SQLite3::SQLite3)
    else()
        # Name of the target before CMake 4.3
        set(PDF4QT_SQLITE_TARGET SQLite::SQLite3)
    endif()
endif()
message(STATUS "SQLite of the application: ${PDF4QT_SQLITE_TARGET}")

set(PDF4QT_LIBAPP_STORAGE_SOURCES
    sources/storage/pdfannotationstylerepository.cpp
    sources/storage/pdfannotationstylerepository.h
    sources/storage/pdfcertificatecacherepository.cpp
    sources/storage/pdfcertificatecacherepository.h
    sources/storage/pdfdatabase.cpp
    sources/storage/pdfdatabase.h
    sources/storage/pdfdatabasenotifier.cpp
    sources/storage/pdfdatabasenotifier.h
    sources/storage/pdfdatabaseschema.cpp
    sources/storage/pdfdatabaseschema.h
    sources/storage/pdfdatabasestatement.cpp
    sources/storage/pdfdatabasestatement.h
    sources/storage/pdfdocumenttoolusage.cpp
    sources/storage/pdfdocumenttoolusage.h
    sources/storage/pdfmeasurescalerepository.cpp
    sources/storage/pdfmeasurescalerepository.h
    sources/storage/pdfocrrepository.cpp
    sources/storage/pdfocrrepository.h
    sources/storage/pdfrecentassemblyrepository.cpp
    sources/storage/pdfrecentassemblyrepository.h
    sources/storage/pdfrecentrepository.cpp
    sources/storage/pdfrecentrepository.h
    sources/storage/pdfrepositoryhelper.cpp
    sources/storage/pdfrepositoryhelper.h
    sources/storage/pdfsettingsrepository.cpp
    sources/storage/pdfsettingsrepository.h
    sources/storage/pdfshortcutrepository.cpp
    sources/storage/pdfshortcutrepository.h
    sources/storage/pdftoolcollectionrepository.cpp
    sources/storage/pdftoolcollectionrepository.h
    sources/storage/pdftoolparameterrepository.cpp
    sources/storage/pdftoolparameterrepository.h
    sources/storage/pdftoolrepository.cpp
    sources/storage/pdftoolrepository.h
    sources/storage/pdfsessionrepository.cpp
    sources/storage/pdfsessionrepository.h
    sources/storage/pdfworkspacerepository.cpp
    sources/storage/pdfworkspacerepository.h
)

set(PDF4QT_LIBAPP_CORE_SOURCES
    sources/core/pdfappcommand.cpp
    sources/core/pdfappcommand.h
    sources/core/pdfappcommandavailability.cpp
    sources/core/pdfappcommandavailability.h
    sources/core/pdfappcommandline.cpp
    sources/core/pdfappcommandline.h
    sources/core/pdfappannotationstylestorage.cpp
    sources/core/pdfappannotationstylestorage.h
    sources/core/pdfappcontext.cpp
    sources/core/pdfappcontext.h
    sources/core/pdfappfolderinfo.cpp
    sources/core/pdfappfolderinfo.h
    sources/core/pdfappinstance.cpp
    sources/core/pdfappinstance.h
    sources/core/pdfapplifetimetokens.cpp
    sources/core/pdfapplifetimetokens.h
    sources/core/pdfapplog.cpp
    sources/core/pdfapplog.h
    sources/core/pdfapplocale.cpp
    sources/core/pdfapplocale.h
    sources/core/pdfappminuteticker.cpp
    sources/core/pdfappminuteticker.h
    sources/core/pdfapppaths.cpp
    sources/core/pdfapppaths.h
    sources/core/pdfappstartupmessage.cpp
    sources/core/pdfappstartupmessage.h
    sources/core/pdfappsysteminfo.cpp
    sources/core/pdfappsysteminfo.h
    sources/core/pdfappthumbnailer.cpp
    sources/core/pdfappthumbnailer.h
    sources/core/pdfapptranslator.cpp
    sources/core/pdfapptranslator.h
    sources/core/pdfappwindowfactory.cpp
    sources/core/pdfappwindowfactory.h
    sources/core/pdfsettingdefinition.cpp
    sources/core/pdfsettingdefinition.h
    sources/core/pdfsettingdefinitions.cpp
    sources/core/pdfsettingdefinitions.h
)

# What's New, the update check, the Markdown parser and the catalog of the manual (step 2)
list(APPEND PDF4QT_LIBAPP_CORE_SOURCES
    sources/core/pdfapphelpcatalog.cpp
    sources/core/pdfapphelpcatalog.h
    sources/core/pdfappmarkdown.cpp
    sources/core/pdfappmarkdown.h
    sources/core/pdfupdatechecker.cpp
    sources/core/pdfupdatechecker.h
    sources/core/pdfwhatsnew.cpp
    sources/core/pdfwhatsnew.h
)

# The window shell, the router and the pages add their files to
# PDF4QT_LIBAPP_SHELL_SOURCES in this file
include(${CMAKE_CURRENT_SOURCE_DIR}/sources/shell/shell.cmake)

# The pages of the routes (Home, Open, Recent, What's New, ...) add their files to
# PDF4QT_LIBAPP_PAGES_SOURCES in this file
include(${CMAKE_CURRENT_SOURCE_DIR}/sources/pages/pages.cmake)

# The document tab (step 3): the model, the view, the panels, the search, the file
# operations and the properties add their files to PDF4QT_LIBAPP_DOCUMENT_SOURCES
include(${CMAKE_CURRENT_SOURCE_DIR}/sources/document/document.cmake)

# The page Settings (step 5): the sections, the rows and the binders of the
# settings add their files to PDF4QT_LIBAPP_SETTINGS_SOURCES
include(${CMAKE_CURRENT_SOURCE_DIR}/sources/settings/settings.cmake)

# The Tools catalog (step 6): the presentation, the state and the collections of
# the tools, the tool pages and the pages of the catalog add their files to
# PDF4QT_LIBAPP_TOOLS_SOURCES
include(${CMAKE_CURRENT_SOURCE_DIR}/sources/tools/tools.cmake)

# The MCP server and the AI page (step 7): the controller, the host, the tools,
# the confirmations and the page add their files to PDF4QT_LIBAPP_MCP_SOURCES
if(PDF4QT_ENABLE_MCP)
    include(${CMAKE_CURRENT_SOURCE_DIR}/sources/mcp/mcp.cmake)
    list(APPEND PDF4QT_LIBAPP_MCP_SOURCES
        sources/storage/pdfmcprepository.cpp
        sources/storage/pdfmcprepository.h)
endif()

add_library(Pdf4QtLibApp SHARED
    sources/pdfappglobal.h
    ${PDF4QT_LIBAPP_STORAGE_SOURCES}
    ${PDF4QT_LIBAPP_CORE_SOURCES}
    ${PDF4QT_LIBAPP_SHELL_SOURCES}
    ${PDF4QT_LIBAPP_PAGES_SOURCES}
    ${PDF4QT_LIBAPP_DOCUMENT_SOURCES}
    ${PDF4QT_LIBAPP_SETTINGS_SOURCES}
    ${PDF4QT_LIBAPP_TOOLS_SOURCES}
    ${PDF4QT_LIBAPP_MCP_SOURCES}
)

include(GenerateExportHeader)

GENERATE_EXPORT_HEADER(Pdf4QtLibApp
                       EXPORT_MACRO_NAME
                       PDF4QTLIBAPPSHARED_EXPORT
                       EXPORT_FILE_NAME "${CMAKE_BINARY_DIR}/${INSTALL_INCLUDEDIR}/pdf4qtlibapp_export.h")

target_link_libraries(Pdf4QtLibApp PUBLIC Pdf4QtLibCore Qt6::Network PRIVATE Pdf4QtLibWidgets Pdf4QtLibFluent)
if(PDF4QT_ENABLE_SIMD AND PDF4QT_HAS_IMAGE_PROCESSING_ARCH)
    target_compile_definitions(Pdf4QtLibApp PRIVATE PDF4QT_IMAGE_PROCESSING=1)
endif()

target_link_libraries(Pdf4QtLibApp PRIVATE Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Svg
                                          Qt6::PrintSupport Qt6::Concurrent)
if(PDF4QT_ENABLE_MCP)
    target_link_libraries(Pdf4QtLibApp PUBLIC Pdf4QtLibMcp)
    target_include_directories(Pdf4QtLibApp PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/sources/mcp)
endif()
if(PDF4QT_ENABLE_SPEECH)
    target_link_libraries(Pdf4QtLibApp PRIVATE Qt6::TextToSpeech Pdf4QtSpeech)
endif()

# Scan to PDF: the scanners (public: the headers of the tool use its values)
target_link_libraries(Pdf4QtLibApp PUBLIC Pdf4QtScanner)
target_link_libraries(Pdf4QtLibApp PRIVATE ${PDF4QT_SQLITE_TARGET})

# Recognize Text (stage O1): the adapter of the engine is optional; without it the tool shows that the
# installation has no OCR engine (sources/tools/pdfappocrengine.cpp is the only file that names it)
if(PDF4QT_ENABLE_OCR)
    target_link_libraries(Pdf4QtLibApp PRIVATE Pdf4QtOcrTesseract)
    target_compile_definitions(Pdf4QtLibApp PRIVATE PDF4QT_OCR_TESSERACT)
endif()

if(WIN32)
    # GetUserNameW, tokens of the processes (owner of the endpoint of the running
    # instance), AllowSetForegroundWindow, auto-hide taskbar of the maximized window
    target_link_libraries(Pdf4QtLibApp PRIVATE advapi32 user32 shell32)

    # Printer properties… of the print dialog (package E of step 3): the settings
    # of the driver (DocumentPropertiesW of winspool) applied to the DEVMODE of the
    # QPrinter through its print engine (a private header of QtPrintSupport, as
    # QPrintDialog of Qt does); without the private headers the button is hidden
    target_link_libraries(Pdf4QtLibApp PRIVATE winspool)
    if(PDF4QT_ENABLE_PRINTER_PROPERTIES)
        find_package(Qt6 QUIET COMPONENTS PrintSupportPrivate)
        if(TARGET Qt6::PrintSupportPrivate)
            target_link_libraries(Pdf4QtLibApp PRIVATE Qt6::PrintSupportPrivate)
            target_compile_definitions(Pdf4QtLibApp PRIVATE PDF4QT_APP_PRINTER_PROPERTIES)
        endif()
    endif()
endif()

if(LINUX_GCC)
    target_link_libraries(Pdf4QtLibApp PUBLIC TBB::tbb)
endif()

target_include_directories(Pdf4QtLibApp PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/sources
    ${CMAKE_CURRENT_SOURCE_DIR}/sources/storage
    ${CMAKE_CURRENT_SOURCE_DIR}/sources/core
    ${CMAKE_CURRENT_SOURCE_DIR}/sources/shell
    ${CMAKE_CURRENT_SOURCE_DIR}/sources/pages
    ${CMAKE_CURRENT_SOURCE_DIR}/sources/document
    ${CMAKE_CURRENT_SOURCE_DIR}/sources/settings
    ${CMAKE_CURRENT_SOURCE_DIR}/sources/tools)
target_include_directories(Pdf4QtLibApp PUBLIC ${CMAKE_BINARY_DIR}/${INSTALL_INCLUDEDIR})

pdf4qt_target_precompile_headers(Pdf4QtLibApp MODULES CORE GUI WIDGETS)

set_target_properties(Pdf4QtLibApp PROPERTIES
                      VERSION ${PDF4QT_VERSION}
                      SOVERSION ${PDF4QT_VERSION}
                      LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
                      RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR})

install(TARGETS Pdf4QtLibApp RUNTIME DESTINATION ${PDF4QT_INSTALL_BIN_DIR} LIBRARY DESTINATION ${PDF4QT_INSTALL_LIB_DIR})
