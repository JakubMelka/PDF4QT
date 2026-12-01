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

// Edit Content, stage E3, package P33, the core (zadani_jadro.md 4.9): the source of a placed image
// (pdfcontentimages.*), the reading of an SVG file into paths (pdfcontentpaintdevice.*), the commands of the images
// (pdfcontentcommands_images.*). The skeleton of the stage made the program and the row of the placeholder
// references; the rows the package writes are listed in the heads of those three headers.

#include <QtTest>

#include "pdfcontentcommands_images.h"
#include "pdfcontenteditsession.h"
#include "pdfcontentimages.h"
#include "pdfcontentpaintdevice.h"

using namespace pdf;

class ContentImagesTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void placeholderReferences();
    void placeholder();
};

void ContentImagesTest::placeholderReferences()
{
    // pdfcontentimages.h, contract 3: the image of a source names its soft mask and its ICC profile by two fixed
    // references, which addToSession replaces by the references of the session. Both are references of new objects
    // (the generation PDFContentEditSession::NEW_OBJECT_GENERATION), so no object of a document can be meant by
    // them, they differ, and they are the same on every call.
    const PDFObjectReference softMask = PDFContentImageFactory::getSoftMaskPlaceholder();
    const PDFObjectReference iccProfile = PDFContentImageFactory::getIccProfilePlaceholder();

    QVERIFY(softMask.isValid());
    QVERIFY(iccProfile.isValid());
    QVERIFY(softMask != iccProfile);
    QCOMPARE(softMask.generation, PDFContentEditSession::NEW_OBJECT_GENERATION);
    QCOMPARE(iccProfile.generation, PDFContentEditSession::NEW_OBJECT_GENERATION);
    QVERIFY(PDFContentImageFactory::getSoftMaskPlaceholder() == softMask);
    QVERIFY(PDFContentImageFactory::getIccProfilePlaceholder() == iccProfile);
}

void ContentImagesTest::placeholder()
{
    QSKIP("The sources of the images, the SVG files and the commands of the images come with package P33 of stage E3.");
}

QTEST_MAIN(ContentImagesTest)

#include "tst_contentimagestest.moc"
