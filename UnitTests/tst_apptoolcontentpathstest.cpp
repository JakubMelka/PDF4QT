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

// Edit Content, stage E3, package P34, the GUI (zadani_gui.md 4.16): the eyedropper
// (pdfappeditcontenttools_eyedropper.*) and the row of the operations with paths of the card Arrange
// (pdfappeditcontentcards_geometry.cpp). The skeleton of the stage made the program; the package writes its rows
// (a fixture of its own: the form of tst_apptoolcontentcardstest.cpp).

#include "appdocumentfixture.h"

#include "pdfappeditcontentregistry.h"
#include "pdfappeditcontenttools_eyedropper.h"

#include <QtTest>

class AppToolContentPathsTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void placeholder();
};

void AppToolContentPathsTest::placeholder()
{
    QSKIP("The eyedropper and the operations with paths come with package P34 of stage E3.");
}

QTEST_MAIN(AppToolContentPathsTest)

#include "tst_apptoolcontentpathstest.moc"
