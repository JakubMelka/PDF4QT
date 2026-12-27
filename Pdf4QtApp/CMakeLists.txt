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

# Executable of the application PDF4QT: a thin main.cpp over Pdf4QtLibApp, with the icon of the
# application (the picture and the sizes made from it: AppIconGenerator/CMakeLists.txt).

add_executable(Pdf4QtApp
    main.cpp
)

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
if(MSVC)
    target_sources(Pdf4QtApp PRIVATE app.manifest)
endif()

target_link_libraries(Pdf4QtApp PRIVATE Pdf4QtLibApp Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets)

set_target_properties(Pdf4QtApp PROPERTIES
    OUTPUT_NAME PDF4QT
    WIN32_EXECUTABLE ON
    MACOSX_BUNDLE OFF
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)

install(TARGETS Pdf4QtApp RUNTIME DESTINATION ${PDF4QT_INSTALL_BIN_DIR} LIBRARY DESTINATION ${PDF4QT_INSTALL_LIB_DIR})
