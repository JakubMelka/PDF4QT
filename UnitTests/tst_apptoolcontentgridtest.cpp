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

// Edit Content, stage E3, package P32, the GUI (zadani_gui.md 4.15, 4.26): the grid, the guides, the snapping
// service and the snap lines (pdfappeditcontentgrid.*), the rulers (pdfappeditcontentrulers.*), the card Grid and
// units (pdfappeditcontentcards_grid.*), the snapping of the Select tool. The skeleton of the stage made the
// program; the package writes its rows (a fixture of its own: the form of tst_apptoolcontentcanvastest.cpp). The
// call of the tools and the place of the rulers are tested by UnitTestsAppToolContentSkeleton.

#include "appdocumentfixture.h"

#include "pdfappeditcontentcards_grid.h"
#include "pdfappeditcontentgrid.h"
#include "pdfappeditcontentregistry.h"
#include "pdfappeditcontentrulers.h"

#include <QtTest>

class AppToolContentGridTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void placeholder();
};

void AppToolContentGridTest::placeholder()
{
    QSKIP("The grid, the guides, the rulers and the snapping come with package P32 of stage E3.");
}

QTEST_MAIN(AppToolContentGridTest)

#include "tst_apptoolcontentgridtest.moc"
