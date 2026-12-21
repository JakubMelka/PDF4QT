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

#include "pdfappocrskewhint.h"
#include "pdfapplocale.h"
#include "pdfapptoolgui_preparescans.h"

#include <cmath>

namespace pdf
{

/// The registration of the part
class PDFAppOcrSkewHintHelper
{
public:
    PDFAppOcrSkewHintHelper() = delete;

    static bool s_isRegistered;
};

bool PDFAppOcrSkewHintHelper::s_isRegistered = false;

void PDFAppOcrSkewHint::registerPart()
{
    PDFAppOcrSkewHintHelper::s_isRegistered = true;
}

bool PDFAppOcrSkewHint::isRegistered()
{
    return PDFAppOcrSkewHintHelper::s_isRegistered;
}

QString PDFAppOcrSkewHint::getInfoText(PDFInteger pageIndex, double skewDegrees)
{
    if (!std::isfinite(skewDegrees))
    {
        return QString();
    }

    const QString page = PDFAppLocale::formatNumber(qint64(pageIndex) + 1);
    const QString angle = PDFAppLocale::getUiLocale().toString(std::abs(skewDegrees), 'f', 1);
    if (isRegistered() && PDFAppToolGUIPrepareScans::isPrepareScansToolRegistered())
    {
        // Frame 117
        return tr("Page %1 is skewed by %2°. Turn on Settings › Image › Straighten skewed pages to straighten the working image; to straighten the visible page "
                  "permanently, run Prepare Scanned Pages before the recognition.").arg(page, angle);
    }

    // Without the other tool (stage O2)
    return tr("Page %1 is skewed by %2°. Turn on Settings › Image › Straighten skewed pages to straighten the working image.").arg(page, angle);
}

}   // namespace pdf
