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

#include "rastertestcatalog.h"
#include "rastertestpages.h"
#include "rastertestscene.h"

#include "pdfcms.h"
#include "pdfdocument.h"
#include "pdfconstants.h"
#include "pdffont.h"
#include "pdfoptionalcontent.h"
#include "pdfrasterscenerecorder.h"

#include <QTest>

using namespace pdf;
using namespace pdftest;

class RasterSceneTest : public QObject
{
    Q_OBJECT

private slots:
    void smoke();
};

void RasterSceneTest::smoke()
{
    auto check = [](const PDFDocument& document, bool isErrorAllowed, QString name)
    {
        PDFOptionalContentActivity activity(&document, OCUsage::View, nullptr);
        const PDFModifiedDocument modifiedDocument(const_cast<PDFDocument*>(&document), &activity);
        PDFFontCache fontCache(DEFAULT_FONT_CACHE_LIMIT, DEFAULT_REALIZED_FONT_CACHE_LIMIT);
        PDFICCProfileCache iccProfileCache;
        fontCache.setDocument(modifiedDocument);
        iccProfileCache.setDocument(modifiedDocument);
        PDFCMSGeneric cms;
        QList<PDFRenderError> errors;
        const PDFRasterScenePointer scene = PDFRasterSceneRecorder::record(document.getCatalog()->getPage(0), &document, &fontCache, &iccProfileCache, &cms, &activity, nullptr, &errors);
        if (!scene) qInfo() << name << "null";
        else if (scene->groups[0].items.empty()) qInfo() << name << "empty";
        if (!isErrorAllowed) for (const PDFRenderError& error : errors) qInfo() << name << error.message;
    };
    for (const RasterTestCase& testCase : RasterTestCatalog::getCases())
        check(testCase.createDocument(), testCase.isErrorAllowed, testCase.name);
    for (const RasterSceneOptions& options : RasterSceneOptions::getRandomSets())
        for (int i = 0; i < 100; ++i)
            check(RasterSceneGenerator(1 + i, options).create().createPage(), false, QString("random %1").arg(i));
}

QTEST_MAIN(RasterSceneTest)

#include "tst_rasterscenetest.moc"
