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

#ifndef PDFGRAPHICSKERNELACCESS_H
#define PDFGRAPHICSKERNELACCESS_H

#include "pdfglobal.h"

#include <QString>

namespace pdf
{
struct PDFGraphicsKernelTable;
struct PDFGraphicsKernelSelection;

/// The kernels of Pdf4QtGraphicsKernel for the code of this library. The library with the kernels has no Qt, so the chosen
/// instruction set is written to the log here.
class PDF4QTLIBCORESHARED_EXPORT PDFGraphicsKernelAccess
{
public:
    PDFGraphicsKernelAccess() = delete;

    /// Kernels chosen for this processor. The first call writes to the log which set it is, and a warning, when the set
    /// named by the variable PDF4QT_GRAPHICS_KERNEL was refused. Can be called from any thread.
    static const PDFGraphicsKernelTable& get();

    /// Text of the log about the chosen set. \p request is the value of the variable.
    static QString getDescription(const PDFGraphicsKernelSelection& selection, const QString& request);

private:
    static bool writeLog();
};

}   // namespace pdf

#endif // PDFGRAPHICSKERNELACCESS_H
