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

#include "pdfoptionalcontentwriter.h"

#include "pdfcontenteditsession.h"

namespace pdf
{

// Edit Content, stage E4, package P42. The contract is the head of pdfoptionalcontentwriter.h. Until the package
// writes it, the writer computes nothing and says so.

PDFObject PDFOptionalContentWriter::createGroup(const QString& name)
{
    Q_UNUSED(name);
    return PDFObject();
}

PDFObject PDFOptionalContentWriter::createNeutralMembership()
{
    return PDFObject();
}

bool PDFOptionalContentWriter::write(const PDFContentEditSession* session,
                                     const PDFContentLayersModel& before,
                                     const PDFContentLayersModel& after,
                                     std::map<PDFObjectReference, PDFObject>* replacedObjects,
                                     QString* errorText)
{
    Q_UNUSED(session);
    Q_UNUSED(before);
    Q_UNUSED(after);
    Q_UNUSED(replacedObjects);

    if (errorText)
    {
        *errorText = tr("The optional content of the document cannot be changed: %1.").arg(tr("the writer is not available yet"));
    }
    return false;
}

bool PDFOptionalContentWriter::writeDeletedUses(const PDFContentEditSession* session,
                                                PDFObjectReference group,
                                                const PDFContentLayerUsage& usage,
                                                std::map<PDFObjectReference, PDFObject>* replacedObjects,
                                                QString* errorText)
{
    Q_UNUSED(session);
    Q_UNUSED(group);
    Q_UNUSED(usage);
    Q_UNUSED(replacedObjects);

    if (errorText)
    {
        *errorText = tr("The optional content of the document cannot be changed: %1.").arg(tr("the writer is not available yet"));
    }
    return false;
}

}   // namespace pdf
