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

#include "pdfgraphicskernelaccess.h"
#include "pdfgraphicskernel.h"

#include <QtGlobal>

namespace pdf
{

const PDFGraphicsKernelTable& PDFGraphicsKernelAccess::get()
{
    [[maybe_unused]] static const bool isLogged = writeLog();
    return PDFGraphicsKernel::get();
}

QString PDFGraphicsKernelAccess::getDescription(const PDFGraphicsKernelSelection& selection, const QString& request)
{
    const QString set = QString::fromLatin1(PDFGraphicsKernel::getName(selection.set));
    switch (selection.choice)
    {
        case PDFGraphicsKernelChoice::Widest:
            return QString("Graphics kernels: instruction set %1").arg(set);

        case PDFGraphicsKernelChoice::Forced:
            return QString("Graphics kernels: instruction set %1, chosen by the variable PDF4QT_GRAPHICS_KERNEL").arg(set);

        case PDFGraphicsKernelChoice::Refused:
            return QString("Graphics kernels: instruction set %1, the set \"%2\" of the variable PDF4QT_GRAPHICS_KERNEL is not known or not supported by this computer").arg(set, request);
    }

    Q_ASSERT(false);
    return QString();
}

bool PDFGraphicsKernelAccess::writeLog()
{
    const PDFGraphicsKernelSelection selection = PDFGraphicsKernel::getSelection();
    const QString description = getDescription(selection, qEnvironmentVariable("PDF4QT_GRAPHICS_KERNEL"));
    if (selection.choice == PDFGraphicsKernelChoice::Refused)
    {
        qWarning("%s", qPrintable(description));
    }
    else
    {
        qInfo("%s", qPrintable(description));
    }

    return true;
}

}   // namespace pdf
