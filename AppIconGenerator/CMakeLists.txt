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

# THE ICON OF THE APPLICATION. Its sources are logo/app-icon-windows.svg (Windows, without a tile) and
# logo/app-icon.svg (Linux), each with its variant without gradients for the sizes up to 48 px (-small),
# square pictures (SVG with the features, which Qt SVG draws: no text, no filters, no clip paths).
# The pictures of the packages are made from them by one command
#
#     cmake --build <build tree> --target app_icons
#
# which draws them in the sizes below and writes them into the source tree: replace the SVG, run
# the command, look at the pictures and commit them. logo/app-icon.svg itself is the icon of the
# launchers of Linux, Pdf4QtApp/app-icon.ico is a finished file of the logo and is not made here.

add_executable(AppIconGenerator EXCLUDE_FROM_ALL main.cpp)
target_link_libraries(AppIconGenerator PRIVATE Qt6::Core Qt6::Gui Qt6::Svg)

set(PDF4QT_ICON_NAME io.github.JakubMelka.Pdf4qt)
set(PDF4QT_ICON_DIR ${CMAKE_SOURCE_DIR}/Desktop)
add_custom_target(app_icons
    # The desktop environments of Linux
    COMMAND AppIconGenerator ${CMAKE_SOURCE_DIR}/logo/app-icon.svg ${CMAKE_SOURCE_DIR}/logo/app-icon-small.svg
            ${PDF4QT_ICON_DIR}/128x128/${PDF4QT_ICON_NAME}.png 128
    # Windows: 44x44, 50x50 and 150x150 are the pictures of AppxManifest.xml.in
    COMMAND AppIconGenerator ${CMAKE_SOURCE_DIR}/logo/app-icon-windows.svg ${CMAKE_SOURCE_DIR}/logo/app-icon-windows-small.svg
            ${PDF4QT_ICON_DIR}/44x44/${PDF4QT_ICON_NAME}.png 44
            ${PDF4QT_ICON_DIR}/50x50/${PDF4QT_ICON_NAME}.png 50
            ${PDF4QT_ICON_DIR}/150x150/${PDF4QT_ICON_NAME}.png 150
    VERBATIM
    COMMENT "Drawing the icons of the application")
