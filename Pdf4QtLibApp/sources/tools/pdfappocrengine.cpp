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

#include "pdfappocrengine.h"

#include "pdfocrengine.h"

#ifdef PDF4QT_OCR_TESSERACT
#include "pdftesseractocrengine.h"
#endif

namespace pdf
{

void PDFAppOcrEngine::registerEngines()
{
#ifdef PDF4QT_OCR_TESSERACT
    // Not registered yet (the start), or the registry was cleared: the factory of the adapter
    if (!PDFOCREngineRegistry::getInstance()->getFactory(QStringLiteral("tesseract")))
    {
        PDFTesseractOCREngineFactory::registerEngine();
    }
#endif
}

bool PDFAppOcrEngine::isBuiltIn()
{
#ifdef PDF4QT_OCR_TESSERACT
    return true;
#else
    return false;
#endif
}

QString PDFAppOcrEngine::getTesseractVersion()
{
#ifdef PDF4QT_OCR_TESSERACT
    return PDFTesseractOCREngineFactory().getVersion();
#else
    return QString();
#endif
}

QString PDFAppOcrEngine::getLeptonicaVersion()
{
#ifdef PDF4QT_OCR_TESSERACT
    // The library names itself: "leptonica-1.85.0"
    const QString version = PDFTesseractOCREngineFactory::getLeptonicaVersion();
    return version.mid(version.lastIndexOf(QLatin1Char('-')) + 1);
#else
    return QString();
#endif
}

bool PDFAppOcrEngine::isEngineAvailable()
{
    return PDFOCREngineRegistry::getInstance()->hasAvailableEngine();
}

}   // namespace pdf
