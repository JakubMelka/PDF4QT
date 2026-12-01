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

// Edit Content, stage E3, package P32, the core (zadani_jadro.md 4.13): the snapping - the index of the targets of
// a page and the engine, which answers a point and a rectangle (pdfcontentsnap.*). The skeleton of the stage made
// the program; the rows the package writes are listed in the head of that header. The call of the tools
// (PDFAppEditContentTool::snapPoint, snapRectangle) is tested by UnitTestsAppToolContentSkeleton.

#include <QtTest>

#include "pdfcontentsnap.h"

class ContentSnapTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void placeholder();
};

void ContentSnapTest::placeholder()
{
    QSKIP("The index of the snap targets and the snap engine come with package P32 of stage E3.");
}

QTEST_MAIN(ContentSnapTest)

#include "tst_contentsnaptest.moc"
