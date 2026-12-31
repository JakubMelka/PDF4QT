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

# Package D of step 3: the search in the document (the text index is in
# Pdf4QtLibCore), the signatures and the speech

list(APPEND PDF4QT_LIBAPP_DOCUMENT_SOURCES
    sources/document/pdfappdocumentsearch.cpp
    sources/document/pdfappdocumentsearch.h
    sources/document/pdfappdocumentsearchcontroller.cpp
    sources/document/pdfappdocumentsearchcontroller.h
    sources/document/pdfappdocumentsearchindex.cpp
    sources/document/pdfappdocumentsearchindex.h
    sources/document/pdfappdocumentsearchpanel.cpp
    sources/document/pdfappdocumentsearchpanel.h
    sources/document/pdfappdocumentsignatures.cpp
    sources/document/pdfappdocumentsignatures.h
    sources/storage/pdftrustedcertificaterepository.cpp
    sources/storage/pdftrustedcertificaterepository.h
)

if(PDF4QT_ENABLE_SPEECH)
    list(APPEND PDF4QT_LIBAPP_DOCUMENT_SOURCES
        sources/document/pdfappdocumentspeech.cpp
        sources/document/pdfappdocumentspeech.h
    )
endif()
