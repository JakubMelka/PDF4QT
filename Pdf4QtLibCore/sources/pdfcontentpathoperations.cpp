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

// Edit Content, stage E3, package P34: the boolean operations of paths. The contract is the head of
// pdfcontentpathoperations.h. The bodies below are the placeholders of the skeleton of the stage (the names of the
// operations are real: they are the JSON of the command); the package replaces compute.

#include "pdfcontentpathoperations.h"

namespace pdf
{

QByteArray PDFContentPathOperations::getOperationName(Operation operation)
{
    switch (operation)
    {
        case Operation::Unite:
            return QByteArrayLiteral("unite");
        case Operation::Subtract:
            return QByteArrayLiteral("subtract");
        case Operation::Intersect:
            return QByteArrayLiteral("intersect");
        case Operation::Exclude:
            return QByteArrayLiteral("exclude");
    }
    return QByteArray();
}

std::optional<PDFContentPathOperations::Operation> PDFContentPathOperations::getOperation(const QByteArray& name)
{
    for (const Operation operation : { Operation::Unite, Operation::Subtract, Operation::Intersect, Operation::Exclude })
    {
        if (name == getOperationName(operation))
        {
            return operation;
        }
    }
    return std::nullopt;
}

std::optional<PDFContentPathRegion> PDFContentPathOperations::compute(Operation operation, const std::vector<PDFContentPathRegion>& operands, QString* errorText)
{
    Q_UNUSED(operation);
    Q_UNUSED(operands);

    if (errorText)
    {
        *errorText = tr("Path operations are not available yet.");
    }
    return std::nullopt;
}

}   // namespace pdf
