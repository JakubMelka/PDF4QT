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

#ifndef PDFAPPOCRSKEWHINT_H
#define PDFAPPOCRSKEWHINT_H

#include "pdfappglobal.h"
#include "pdfglobal.h"

#include <QCoreApplication>
#include <QString>

namespace pdf
{

/// THE HINT OF FRAME 117 (convert-ocr-skewed, joint stage O5 + O6 + O8, package WIRE): the info bar of Recognize Text
/// under a page the analysis found skewed, while the working image is not straightened - "Page 10 is skewed by 1.8°.
/// Turn on Settings › Image › Straighten skewed pages to straighten the working image; to straighten the visible page
/// permanently, run Prepare Scanned Pages before the recognition." The second half names the other tool only (no link
/// is drawn) and only while that tool is registered (behind the developer setting until stage O7); without it the
/// sentence of stage O2 ends after "the working image". The detail "Skewed 1.8°" of the page row and the status "Page
/// 10: skew 1.8° detected by the analysis" are those of stage O2 (pdfappocrpagedelegate.cpp, pdfappocrphase.cpp).
///
/// registerPart is called at the line WIRE of PDFAppToolGUIOcr::registerParts; the canvas of the tool asks getInfoText.
/// Pure texts, GUI thread.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrSkewHint
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppOcrSkewHint)

public:
    PDFAppOcrSkewHint() = delete;

    /// The part of the stage: the info bar names Prepare Scanned Pages from now on
    static void registerPart();

    /// The part was registered (process wide)
    static bool isRegistered();

    /// The text of the info bar of page \p pageIndex (from 0) skewed by \p skewDegrees (its absolute value is shown with
    /// one decimal); empty for a value that is not finite
    static QString getInfoText(PDFInteger pageIndex, double skewDegrees);
};

}   // namespace pdf

#endif // PDFAPPOCRSKEWHINT_H
