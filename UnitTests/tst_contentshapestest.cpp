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

// Edit Content, stage E3, package P31, the core (zadani.md 12.2, zadani_jadro.md 4.10, 4.13): the shapes and the
// resize of a path (pdfcontentshapes.*), the commands of the paths and of the clipping groups
// (pdfcontentcommands_shapes.*). The skeleton of the stage made the program; the rows the package writes are listed
// in the heads of those two headers. The base of the resize (who is asked, with which matrix, what is written
// around the call) is tested by UnitTestsContentCommands (resizeIsTransformWithoutFunction, resizeCallsTheFunction,
// resizeAroundTheFunction, resizeJsonAndMerge, matchSizeIsResize).

#include <QtTest>

#include "pdfcontentcommands_shapes.h"
#include "pdfcontentshapes.h"

class ContentShapesTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void placeholder();
};

void ContentShapesTest::placeholder()
{
    QSKIP("The shapes, the resize of a path and the commands of the paths come with package P31 of stage E3.");
}

QTEST_MAIN(ContentShapesTest)

#include "tst_contentshapestest.moc"
