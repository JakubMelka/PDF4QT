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


#ifndef RASTERTESTCATALOG_H
#define RASTERTESTCATALOG_H

// The catalog of the synthetic pages of the new transparency renderer (roadmap/transparency-renderer-speed.md): a case
// for every defect 1 - 27 of its chapter 1, for every row of its chapter 2 and for every topic of the Ghent suite, and
// the pairs of "Equal pages" of its chapter 7. The expected colors come from the reference compositor, or are computed in
// the comment of the case; never from a renderer.
//
// Every case names the wrong renderer it finds (RasterTestCase::wrongRenderer): a page that a renderer without the tested
// feature draws right too is of no use.
//
// How to add a case: write a function that returns a RasterTestCase (rastertestcatalog.cpp, RasterTestCaseFactory) and
// add it to createCases, and its wrong renderer to getWrongRenderers. A page made of rectangles is a RasterScene, its areas and colors are then computed. For another
// page write the content and give the areas with the elements that lie in them (createArea).
//
// How to draw the catalog by a renderer: a RasterTestDrawer and RasterTestCase::check. The defects 28 - 55 of the
// normal view have their own tests.

#include "rastertestpages.h"
#include "rastertestscene.h"

#include <QByteArray>
#include <QString>
#include <QStringList>

#include <functional>
#include <vector>

namespace pdftest
{

/// One page with the expected colors of its areas
struct RasterTestCase
{
    QByteArray name;

    /// What the case covers, from RasterTestCatalog::getRequiredTopics
    QStringList topics;

    /// The clauses of ISO 32000-2
    QString clauses;

    std::function<pdf::PDFDocument()> createDocument;
    std::vector<RasterTestArea> areas;

    /// The error of a renderer that the case finds, the reason why it is here
    QString wrongRenderer;

    RasterTestDrawOptions options;

    /// The tolerance on the paper
    double tolerance = RasterTestComparison::TOLERANCE_8_BIT;

    /// The tolerance of the result of the page group. It is larger only for a color converted by a profile (the tables of
    /// the profiles), for shadings with a gradient and for partial coverage; the case says why.
    double groupTolerance = RasterTestComparison::TOLERANCE_PAGE_GROUP;

    /// The page has an object that a reader may refuse (the case is about it), so an error is allowed
    bool isErrorAllowed = false;

    /// The normal view has to draw the page correctly also without the new renderer: it uses only opaque objects,
    /// constant alphas, clips, images and shadings. The others are not drawn by any test yet.
    bool isDrawnByNormalView = false;

    /// Draws the page and compares it. An empty text is a success.
    QString check(const RasterTestDrawer& drawer) const;
};

/// Two descriptions of the same picture
struct RasterTestPair
{
    QByteArray name;
    QString clauses;

    std::function<pdf::PDFDocument()> createFirst;
    std::function<pdf::PDFDocument()> createSecond;

    /// The compared areas in the coordinates of the (unrotated) second page; empty = the whole picture
    std::vector<QRectF> areas;

    RasterTestDrawOptions options;
    double tolerance = RasterTestComparison::TOLERANCE_8_BIT;
    double groupTolerance = RasterTestComparison::TOLERANCE_PAGE_GROUP;
    bool isDrawnByNormalView = false;

    /// Draws both pages by the same renderer and compares them. An empty text is a success.
    QString check(const RasterTestDrawer& drawer) const;
};

/// The catalog
class RasterTestCatalog
{
public:
    RasterTestCatalog() = delete;

    static const std::vector<RasterTestCase>& getCases();
    static const std::vector<RasterTestPair>& getPairs();

    /// Returns the case, or throws an exception
    static const RasterTestCase& getCase(const QByteArray& name);

    /// Every topic that has to have a case: "defect 1" ... "defect 27", "model <row>", "ghent <patch>"
    static QStringList getRequiredTopics();

    /// The patches of the Ghent suite without a case, with the reason
    static QStringList getExcludedTopics();
};

}   // namespace pdftest

#endif // RASTERTESTCATALOG_H
