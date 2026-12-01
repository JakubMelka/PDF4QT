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

// Edit Content, stage E3, package P31, the GUI (zadani_gui.md 4.16, row 4 of the frames; zadani.md 12.2): the shape
// tools, the pen and the freehand tool (pdfappeditcontenttools_shapes.*), the node editing
// (pdfappeditcontenttools_nodes.*), the clipping (pdfappeditcontenttools_clip.*), the card of the nodes and of the
// clipping (pdfappeditcontentcards_path.*), the appearance of the next shape of the card Fill and stroke. The
// skeleton of the stage made the program; the package writes its rows (a fixture of its own: the form of
// tst_apptoolcontentcardstest.cpp).

#include "appdocumentfixture.h"

#include "pdfappeditcontentcards_path.h"
#include "pdfappeditcontentregistry.h"
#include "pdfappeditcontenttools_clip.h"
#include "pdfappeditcontenttools_nodes.h"
#include "pdfappeditcontenttools_shapes.h"

#include <QtTest>

class AppToolContentShapesTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void placeholder();
};

void AppToolContentShapesTest::placeholder()
{
    QSKIP("The shape tools, the node editing and the clipping come with package P31 of stage E3.");
}

QTEST_MAIN(AppToolContentShapesTest)

#include "tst_apptoolcontentshapestest.moc"
