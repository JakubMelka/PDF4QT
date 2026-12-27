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

# The installer of Windows (MSI, WiX Toolset 3.14). Its content is the folder made by the install
# rules, there is no second list of the files:
#
#     cmake --install <build tree>
#     <build tree>/WixInstaller/createInstaller.ps1
#
# The script writes the components of all installed files (GenerateFiles.cmake), builds the MSI from
# them and from Product.wxs (the product, the shortcut, the types of the files) and compares the
# finished MSI with the folder (check_package.py). The binaries are signed between the two commands.

if(WIN32 AND MSVC AND PDF4QT_INSTALL_PREPARE_WIX_INSTALLER)
    set(PDF4QT_PACKAGE_DIR "${CMAKE_INSTALL_PREFIX}/${PDF4QT_INSTALL_BIN_DIR}")
    configure_file(Product.wxs.in Product.wxs @ONLY)
    configure_file(createInstaller.ps1.in createInstaller.ps1 @ONLY)
    configure_file(explic.rtf explic.rtf COPYONLY)
endif()
