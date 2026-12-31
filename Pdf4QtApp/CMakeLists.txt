# CMakeLists.txt | Pdf4QtApp/CMakeLists.txt | rev 1.8.0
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

if(PDF4QT_READER_ONLY)
    add_library(Pdf4QtReader OBJECT readerview.cpp readerview.h readerfeatures.cpp readerfeatures.h
                                   readerwindow.cpp readerwindow.h)
    target_include_directories(Pdf4QtReader PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(Pdf4QtReader PUBLIC Pdf4QtLibCore Pdf4QtLibWidgets Qt6::Core Qt6::Gui
                                             Qt6::Widgets Qt6::PrintSupport Qt6::Concurrent)
    add_executable(Pdf4QtApp readermain.cpp)
    target_link_libraries(Pdf4QtApp PRIVATE Pdf4QtReader)

    if(PDF4QT_BUILD_TESTS)
        add_executable(UnitTestsImageScaling ../UnitTests/tst_imagescalingtest.cpp)
        target_link_libraries(UnitTestsImageScaling PRIVATE Pdf4QtLibCore Pdf4QtImageProcessing Qt6::Gui Qt6::Test)
        set_target_properties(UnitTestsImageScaling PROPERTIES
            RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR})
        add_test(NAME UnitTestsImageScaling COMMAND UnitTestsImageScaling)
        add_executable(UnitTestsReader ../UnitTests/tst_readertest.cpp)
        target_link_libraries(UnitTestsReader PRIVATE Pdf4QtReader Qt6::Test)
        set_target_properties(UnitTestsReader PROPERTIES
            RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR})
        add_test(NAME UnitTestsReader COMMAND UnitTestsReader -platform offscreen)
        add_test(NAME ReaderVersion COMMAND Pdf4QtApp --version)
        set_tests_properties(ReaderVersion PROPERTIES PASS_REGULAR_EXPRESSION "PDF4QT ${PDF4QT_VERSION}")
    endif()
else()
    add_executable(Pdf4QtApp main.cpp)
    target_link_libraries(Pdf4QtApp PRIVATE Pdf4QtLibApp Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets)
endif()

qt_add_resources(Pdf4QtApp appicon
    PREFIX "/pdf4qtapp"
    FILES app-icon.ico
)

if(WIN32)
    # The icon and the version information of PDF4QT.exe
    string(REPLACE "." "," PDF4QT_VERSION_COMMAS ${PDF4QT_VERSION})
    configure_file(app.rc.in app.rc @ONLY)
    target_sources(Pdf4QtApp PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/app.rc)
endif()
pdf4qt_add_windows_manifest(Pdf4QtApp app.manifest)

set_target_properties(Pdf4QtApp PROPERTIES
    OUTPUT_NAME PDF4QT
    WIN32_EXECUTABLE ON
    MACOSX_BUNDLE OFF
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)

install(TARGETS Pdf4QtApp RUNTIME DESTINATION ${PDF4QT_INSTALL_BIN_DIR} LIBRARY DESTINATION ${PDF4QT_INSTALL_LIB_DIR})
