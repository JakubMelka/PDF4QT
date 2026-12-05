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

// Edit Content, stage E4, package P42 (layers), the GUI: the tab Layers (the tree of the order, the eye of the editor,
// the counts, a new layer, the drop of an object onto a layer, Delete Layer with its dialog), the cards Layer and
// Layer and tag (pdfappeditcontentpanels_layers.*, pdfappeditcontentcards_layer.*).

#include "pdfappeditcontentcards_layer.h"
#include "pdfappeditcontentpanels_layers.h"

#include <QtTest>

class AppToolContentLayersTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void placeholder();
};

void AppToolContentLayersTest::placeholder()
{
    // The package replaces this row by its rows (the skeleton of stage E4: the program, its build and its row in
    // arch/tests.md exist)
    QSKIP("The rows of this program are written by its package.");
}

QTEST_MAIN(AppToolContentLayersTest)

#include "tst_apptoolcontentlayerstest.moc"
