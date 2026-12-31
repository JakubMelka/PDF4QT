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

add_library(Pdf4QtLibWidgets SHARED
    sources/pdfwidgettool.cpp
    sources/pdfwidgetutils.cpp
    sources/pdfwidgettool.h
    sources/pdfwidgetutils.h
    sources/pdfdrawwidget.cpp
    sources/pdfdrawwidget.h
    sources/pdfwidgetannotation.h
    sources/pdfwidgetannotation.cpp
    sources/pdfitemmodels.cpp
    sources/pdfitemmodels.h
    sources/pdfwidgetformmanager.h
    sources/pdfwidgetformmanager.cpp
    sources/pdftexteditpseudowidget.cpp
    sources/pdftexteditpseudowidget.h
    sources/pdfdrawspacecontroller.cpp
    sources/pdfdrawspacecontroller.h
    sources/pdfcompiler.cpp
    sources/pdfcompiler.h
    sources/pdfdocumentdrawinterface.h
    sources/pdfwidgetsglobal.h
)

include(GenerateExportHeader)

GENERATE_EXPORT_HEADER(Pdf4QtLibWidgets
                       EXPORT_MACRO_NAME
                       PDF4QTLIBWIDGETSSHARED_EXPORT
                       EXPORT_FILE_NAME "${CMAKE_BINARY_DIR}/${INSTALL_INCLUDEDIR}/pdf4qtlibwidgets_export.h")

target_link_libraries(Pdf4QtLibWidgets PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Widgets)

if(PDF4QT_READER_ONLY)
    # The canvas needs the Qt-only lifetime implementation, but no Fluent UI.
    # Export it from the Widgets DLL under its existing public header names.
    set(_lifetime_dir "${CMAKE_CURRENT_SOURCE_DIR}/../Pdf4QtLibFluent/sources")
    target_sources(Pdf4QtLibWidgets PRIVATE
        "${_lifetime_dir}/pdfdeferreddeletion.cpp"
        "${_lifetime_dir}/pdfdeferreddeletion.h"
    )
    target_include_directories(Pdf4QtLibWidgets PUBLIC "${_lifetime_dir}")
    generate_export_header(Pdf4QtLibWidgets
        BASE_NAME Pdf4QtLibFluent
        EXPORT_MACRO_NAME PDF4QTLIBFLUENTSHARED_EXPORT
        EXPORT_FILE_NAME "${CMAKE_BINARY_DIR}/${INSTALL_INCLUDEDIR}/pdf4qtlibfluent_export.h")
else()
    target_sources(Pdf4QtLibWidgets PRIVATE
        sources/pdfadvancedtools.cpp
        sources/pdfadvancedtools.h
        sources/pdfannotationstyle.cpp
        sources/pdfannotationstyle.h
        sources/pdfpagecontenteditortools.cpp
        sources/pdfpagecontenteditortools.h
        sources/pdfpagecontentelements.cpp
        sources/pdfpagecontentelements.h
    )
    target_link_libraries(Pdf4QtLibWidgets PRIVATE Pdf4QtLibFluent Qt6::Svg)
endif()

if(LINUX_GCC)
    target_link_libraries(Pdf4QtLibWidgets PUBLIC TBB::tbb)
endif()

target_include_directories(Pdf4QtLibWidgets INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/sources)
target_include_directories(Pdf4QtLibWidgets PUBLIC ${CMAKE_BINARY_DIR}/${INSTALL_INCLUDEDIR})

pdf4qt_target_precompile_headers(Pdf4QtLibWidgets MODULES CORE GUI WIDGETS)

set_target_properties(Pdf4QtLibWidgets PROPERTIES
                      VERSION ${PDF4QT_VERSION}
                      SOVERSION ${PDF4QT_VERSION}
                      LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
                      RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR})

install(TARGETS Pdf4QtLibWidgets RUNTIME DESTINATION ${PDF4QT_INSTALL_BIN_DIR} LIBRARY DESTINATION ${PDF4QT_INSTALL_LIB_DIR})
