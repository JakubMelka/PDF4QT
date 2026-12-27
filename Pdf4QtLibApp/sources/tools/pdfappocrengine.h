// MIT License
//
// Copyright (c) 2018-2026 Jakub Melka and Contributors
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in all
// copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.

#ifndef PDFAPPOCRENGINE_H
#define PDFAPPOCRENGINE_H

#include "pdfappglobal.h"

#include <QString>

namespace pdf
{

/// THE OCR ENGINE OF THE NEW APPLICATION (requirement W21 of the inventory). The application links
/// the adapter Pdf4QtOcrTesseract only when it is built with PDF4QT_ENABLE_OCR (the adapter is the
/// only module that includes Tesseract and Leptonica); this class is the only place of
/// Pdf4QtLibApp that names it.
///
/// A build without the option compiles, links and runs: no engine is registered, isBuiltIn() is
/// false and the tool shows the frame convert-ocr-no-engine.
///
/// ONE answer to "is there an engine": isEngineAvailable() - the registry of the core has a
/// factory that says it is available. The page of the tool, the suggestions of the result dialog
/// (PDFDocumentToolAvailability::isTesseractAvailable) and from stage O7 the assistant read this
/// one function. (A test registers PDFOCRTestEngineFactory in the registry, or takes the factories
/// out of it, and gets the other answer.)
///
/// The built-in models come from PDFOCRModelManager::getDefaultBuiltInDirectory: the folder
/// "ocr" next to the executable (in a build tree <build>/usr/bin/ocr, extracted by the top level
/// CMakeLists.txt only with PDF4QT_ENABLE_OCR), or the folder of PDF4QT_OCR_DATA_DIRECTORY.
///
/// GUI thread; no state of its own.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrEngine
{
public:
    PDFAppOcrEngine() = delete;

    /// Registers the engine the application was built with in PDFOCREngineRegistry. Called by the
    /// constructor of PDFAppContext; a second call changes nothing and restores a cleared registry.
    static void registerEngines();

    /// The application was built with an engine
    static bool isBuiltIn();

    /// Version of the linked Tesseract ("5.5.1") and of its library Leptonica ("1.85.0");
    /// empty without an engine
    static QString getTesseractVersion();
    static QString getLeptonicaVersion();

    /// An engine is registered and available now
    static bool isEngineAvailable();
};

}   // namespace pdf

#endif // PDFAPPOCRENGINE_H
