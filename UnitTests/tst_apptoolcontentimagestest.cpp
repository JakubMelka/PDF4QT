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

// Edit Content, stage E3, package P33, the GUI (zadani_gui.md 4.16, 4.22): the tool of the images, the placing, the
// crop and the drop of a file on the canvas (pdfappeditcontenttools_image.*), the cards Image and Placing
// (pdfappeditcontentcards_image.*), the picture of the clipboard. The skeleton of the stage made the program; the
// package writes its rows (a fixture of its own: the form of tst_apptoolcontentclipboardtest.cpp).

#include "appdocumentfixture.h"

#include "pdfappeditcontentcards_image.h"
#include "pdfappeditcontentregistry.h"
#include "pdfappeditcontenttools_image.h"

#include <QtTest>

class AppToolContentImagesTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void placeholder();
};

void AppToolContentImagesTest::placeholder()
{
    QSKIP("The tool of the images and the cards Image and Placing come with package P33 of stage E3.");
}

QTEST_MAIN(AppToolContentImagesTest)

#include "tst_apptoolcontentimagestest.moc"
