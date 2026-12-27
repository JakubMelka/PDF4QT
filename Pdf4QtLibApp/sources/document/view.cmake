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

# Package B of step 3: the document view (canvas, toolbar, status bar, info bars)
# and the commands of the view

list(APPEND PDF4QT_LIBAPP_DOCUMENT_SOURCES
    sources/document/pdfappdocumentcanvaskeys.cpp
    sources/document/pdfappdocumentcanvaskeys.h
    sources/document/pdfappdocumentinfobar.cpp
    sources/document/pdfappdocumentinfobar.h
    sources/document/pdfappdocumentinitialview.cpp
    sources/document/pdfappdocumentinitialview.h
    sources/document/pdfappdocumentmenus.cpp
    sources/document/pdfappdocumentmenus.h
    sources/document/pdfappdocumentsoftproof.cpp
    sources/document/pdfappdocumentsoftproof.h
    sources/document/pdfappdocumentstatusbar.cpp
    sources/document/pdfappdocumentstatusbar.h
    sources/document/pdfappdocumenttoolbar.cpp
    sources/document/pdfappdocumenttoolbar.h
    sources/document/pdfappdocumentview.cpp
    sources/document/pdfappdocumentview.h
    sources/document/pdfappdocumentviewcommands.cpp
    sources/document/pdfappdocumentviewcommands.h
    sources/document/pdfappviewstate.cpp
    sources/document/pdfappviewstate.h
)
