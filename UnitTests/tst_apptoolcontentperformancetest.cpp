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

// Edit Content, stage E6: the performance pass of the tool (the contract 8 of pdfappeditcontentscene.h). The
// documents are built here (ContentPerformanceDocuments, no file of the disk). COUNT rows run always and assert the
// work of an operation (items built, walks, full builds), never a time; the expected counts follow from the content
// the row wrote. MEASUREMENT rows run only with PDF4QT_CONTENT_MEASURE=<file>: they append the lines
// "operation;document;milliseconds" (the median of 5 runs) to the file and assert nothing; without the variable they
// have nothing to do and return.

// The header of the scene first: it compiles alone (it includes what it uses)
#include "pdfappeditcontentscene.h"

#include "appdocumentfixture.h"
#include "contenttestdocuments.h"

#include "pdfappeditcontentcards_groups.h"
#include "pdfappeditcontentcontext.h"
#include "pdfappeditcontentisolation.h"
#include "pdfappeditcontentitems.h"
#include "pdfappeditcontentregistry.h"
#include "pdfappeditcontentselection.h"
#include "pdfappeditcontenttextedit.h"
#include "pdfappeditcontenttools.h"
#include "pdfappeditcontenttools_text.h"
#include "pdfappeditcontentview.h"
#include "pdfdeferreddeletion.h"

#include "pdfcontentcommands.h"
#include "pdfcontenteditsession.h"
#include "pdfdocumentbuilder.h"

#include <QElapsedTimer>
#include <QFile>
#include <QImage>
#include <QPainter>
#include <QScrollBar>
#include <QSignalSpy>
#include <QVBoxLayout>
#include <QtTest>

#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>
#include <vector>

using Context = pdf::PDFAppEditContentContext;
using Registry = pdf::PDFAppEditContentRegistry;
using Kind = pdf::PDFContentNodeKind;
using NodeReference = pdf::PDFContentNodeReference;

/// The documents of the pass (contract 8): built in memory, the sizes are parameters
class ContentPerformanceDocuments
{
public:
    ContentPerformanceDocuments() = delete;

    using D = pdftest::ContentTestDocuments;
    using ResourcesFactory = std::function<pdf::PDFObject(pdf::PDFDocumentBuilder*)>;

    /// The distance of the cells of the grids of the documents
    static constexpr int PITCH = 4;

    /// The number of the columns of a grid of \p count cells (a square)
    static int getColumns(int count) { return qMax(1, int(std::ceil(std::sqrt(qreal(count))))); }

    /// One page [0 0 width height] with one content stream and the resources of the factory
    static pdf::PDFDocumentPointer createPage(const QByteArray& content, const ResourcesFactory& createResources, qreal width, qreal height)
    {
        pdf::PDFDocumentBuilder builder;
        const pdf::PDFObjectReference page = builder.appendPage(QRectF(0, 0, width, height));
        const pdf::PDFObject contents = D::addStreamObject(&builder, D::DictionaryEntries(), content);
        const pdf::PDFObject resources = createResources ? createResources(&builder) : D::createDictionaryObject({ });
        builder.mergeTo(page, D::createDictionaryObject({ { "Resources", resources }, { "Contents", contents } }));
        return pdf::PDFDocumentPointer(new pdf::PDFDocument(builder.build()));
    }

    /// (a) The blue color, then \p count filled rectangles 3 x 3 in a square grid of PITCH: the content root holds one
    /// state run and \p count paths - \p count items
    static pdf::PDFDocumentPointer createRectangles(int count)
    {
        const int columns = getColumns(count);
        QByteArray content("0 0 1 rg\n");
        content.reserve(count * 24);
        for (int i = 0; i < count; ++i)
        {
            content += QByteArray::number(PITCH + (i % columns) * PITCH) + ' ' + QByteArray::number(PITCH + (i / columns) * PITCH) + " 3 3 re f\n";
        }
        const qreal size = (columns + 2) * PITCH;
        return createPage(content, ResourcesFactory(), size, size);
    }

    /// (b) 200 stroked paths with \p segments segments together (each "m" and each "l" is one segment, ISO 32000-2,
    /// 8.5.2): a zigzag of segments / 200 segments per path in its own row of the page
    static pdf::PDFDocumentPointer createPaths(int segments)
    {
        constexpr int PATH_COUNT = 200;
        const int perPath = qMax(1, segments / PATH_COUNT);
        QByteArray content("0.5 w\n");
        content.reserve(qsizetype(segments) * 14);
        for (int path = 0; path < PATH_COUNT; ++path)
        {
            const int y = 10 + path * 5;
            content += "0 " + QByteArray::number(y) + " m\n";
            for (int segment = 1; segment < perPath; ++segment)
            {
                const QByteArray x = QByteArray::number(qreal(segment) * 1000.0 / perPath, 'f', 3);
                content += x + ' ' + QByteArray::number(y + (segment % 2) * 3) + " l\n";
            }
            content += "S\n";
        }
        return createPage(content, ResourcesFactory(), 1010, 10 + PATH_COUNT * 5 + 10);
    }

    /// (c) \p lines text objects of one line each in the Type 3 font /T3 of the test documents (its glyphs are the
    /// procedures of the font, no font file and no font of the system): "ABAB" at 10 pt, 50 lines in a column
    static pdf::PDFDocumentPointer createTexts(int lines)
    {
        constexpr int LINES_PER_COLUMN = 50;
        QByteArray content;
        content.reserve(lines * 48);
        for (int i = 0; i < lines; ++i)
        {
            content += "BT /T3 10 Tf " + QByteArray::number(10 + (i / LINES_PER_COLUMN) * 100) + ' ' + QByteArray::number(10 + (i % LINES_PER_COLUMN) * 12) + " Td (ABAB) Tj ET\n";
        }
        const int columns = (lines + LINES_PER_COLUMN - 1) / LINES_PER_COLUMN;
        return createPage(content, [](pdf::PDFDocumentBuilder* builder)
        {
            return D::createDictionaryObject({ { "Font", D::createDictionaryObject({ { "T3", D::addType3FontObject(builder) } }) } });
        }, 20 + columns * 100, 20 + LINES_PER_COLUMN * 12);
    }

    /// (d) The form /Fm of ten squares 1 x 1 (no state run: ten paths, ten items a use) used \p uses times, each use in
    /// a group "q cm /Fm Do Q" of a grid
    static pdf::PDFDocumentPointer createFormUses(int uses)
    {
        const int columns = getColumns(uses);
        QByteArray content;
        content.reserve(uses * 40);
        for (int i = 0; i < uses; ++i)
        {
            content += "q 1 0 0 1 " + QByteArray::number(10 + (i % columns) * 25) + ' ' + QByteArray::number(10 + (i / columns) * 5) + " cm /Fm Do Q\n";
        }
        return createPage(content, [](pdf::PDFDocumentBuilder* builder)
        {
            QByteArray formContent;
            for (int i = 0; i < 10; ++i)
            {
                formContent += QByteArray::number(i * 2) + " 0 1 1 re f ";
            }
            const pdf::PDFObject form = D::addStreamObject(builder, { { "Type", pdf::PDFObject::createName("XObject") },
                                                                      { "Subtype", pdf::PDFObject::createName("Form") },
                                                                      { "BBox", D::createIntegerArrayObject({ 0, 0, 20, 2 }) },
                                                                      { "Resources", D::createDictionaryObject({ }) } }, formContent);
            return D::createDictionaryObject({ { "XObject", D::createDictionaryObject({ { "Fm", form } }) } });
        }, 20 + columns * 25, 20 + columns * 5);
    }

    /// A colored tiling pattern (/PaintType 1), /BBox [0 0 10 10], steps 10, no resources of its own beyond an empty
    /// dictionary (so its cell draws no other pattern or form)
    static pdf::PDFObject addTiling(pdf::PDFDocumentBuilder* builder, const QByteArray& cell)
    {
        return D::addStreamObject(builder, { { "Type", pdf::PDFObject::createName("Pattern") },
                                             { "PatternType", pdf::PDFObject::createInteger(1) },
                                             { "PaintType", pdf::PDFObject::createInteger(1) },
                                             { "TilingType", pdf::PDFObject::createInteger(1) },
                                             { "BBox", D::createIntegerArrayObject({ 0, 0, 10, 10 }) },
                                             { "XStep", pdf::PDFObject::createInteger(10) },
                                             { "YStep", pdf::PDFObject::createInteger(10) },
                                             { "Resources", D::createDictionaryObject({ }) } }, cell);
    }

    /// The cell of /P0 with \p count red squares 1 x 1 (the first at 0 0, then along the rows of the cell)
    static QByteArray createCell(int count)
    {
        QByteArray cell("1 0 0 rg ");
        for (int i = 0; i < count; ++i)
        {
            cell += QByteArray::number((i % 5) * 2) + ' ' + QByteArray::number(((i / 5) % 5) * 2) + " 1 1 re f ";
        }
        return cell;
    }

    /// (e) The rectangle 10 10 40 40 filled with the tiling pattern /P0 (its cell: \p cellObjects red squares), then
    /// \p others rectangles 3 x 3 filled with /P1 (its cell: one green square 0 0 5 5) and \p others plain blue ones:
    /// 1 + 2 others paths, items of the page
    static pdf::PDFDocumentPointer createPatterns(int cellObjects, int others)
    {
        const int columns = getColumns(others);
        QByteArray content("/Pattern cs /P0 scn 10 10 40 40 re f\n/P1 scn\n");
        for (int i = 0; i < others; ++i)
        {
            content += QByteArray::number(60 + (i % columns) * PITCH) + ' ' + QByteArray::number(10 + (i / columns) * PITCH) + " 3 3 re f\n";
        }
        content += "0 0 1 rg\n";
        for (int i = 0; i < others; ++i)
        {
            content += QByteArray::number(60 + (i % columns) * PITCH) + ' ' + QByteArray::number(110 + (i / columns) * PITCH) + " 3 3 re f\n";
        }
        return createPage(content, [cellObjects](pdf::PDFDocumentBuilder* builder)
        {
            return D::createDictionaryObject({ { "Pattern", D::createDictionaryObject({ { "P0", addTiling(builder, createCell(cellObjects)) },
                                                                                        { "P1", addTiling(builder, QByteArray("0 1 0 rg 0 0 5 5 re f")) } }) } });
        }, 200, 200);
    }

    /// The pattern /P0 (its cell: one red square 0 0 10 10, the whole cell) used on the page and inside of the form /Fm:
    /// the use of /Fm at the origin, its use moved by 50 along x (a group), the rectangle 100 100 20 20 filled with /P0
    /// and the blue square 150 150 20 20. /Fm (/BBox [0 0 20 20]) fills 0 0 20 20 with /P0. Items of the page: two
    /// uses, one group, two paths; one item in each use of the form.
    static pdf::PDFDocumentPointer createPatternInForm()
    {
        const QByteArray content("/Fm Do q 1 0 0 1 50 0 cm /Fm Do Q /Pattern cs /P0 scn 100 100 20 20 re f 0 0 1 rg 150 150 20 20 re f\n");
        return createPage(content, [](pdf::PDFDocumentBuilder* builder)
        {
            const pdf::PDFObject patterns = D::createDictionaryObject({ { "P0", addTiling(builder, QByteArray("1 0 0 rg 0 0 10 10 re f")) } });
            const pdf::PDFObject form = D::addStreamObject(builder, { { "Type", pdf::PDFObject::createName("XObject") },
                                                                      { "Subtype", pdf::PDFObject::createName("Form") },
                                                                      { "BBox", D::createIntegerArrayObject({ 0, 0, 20, 20 }) },
                                                                      { "Resources", D::createDictionaryObject({ { "Pattern", patterns } }) } },
                                                           QByteArray("/Pattern cs /P0 scn 0 0 20 20 re f"));
            return D::createDictionaryObject({ { "XObject", D::createDictionaryObject({ { "Fm", form } }) }, { "Pattern", patterns } });
        }, 200, 200);
    }

    /// Three squares 20 x 20 of the page: filled with /P0 (its cell: a red square 0 0 10 10), with /P2 (its cell fills
    /// itself with /P0 - /P0 is in the resources of the cell, ISO 32000-2, 8.7.3.1) and plain blue
    static pdf::PDFDocumentPointer createNestedPatterns()
    {
        const QByteArray content("/Pattern cs /P0 scn 10 10 20 20 re f /P2 scn 40 10 20 20 re f 0 0 1 rg 70 10 20 20 re f\n");
        return createPage(content, [](pdf::PDFDocumentBuilder* builder)
        {
            const pdf::PDFObject zero = addTiling(builder, QByteArray("1 0 0 rg 0 0 10 10 re f"));
            const pdf::PDFObject two = D::addStreamObject(builder, { { "Type", pdf::PDFObject::createName("Pattern") },
                                                                     { "PatternType", pdf::PDFObject::createInteger(1) },
                                                                     { "PaintType", pdf::PDFObject::createInteger(1) },
                                                                     { "TilingType", pdf::PDFObject::createInteger(1) },
                                                                     { "BBox", D::createIntegerArrayObject({ 0, 0, 10, 10 }) },
                                                                     { "XStep", pdf::PDFObject::createInteger(10) },
                                                                     { "YStep", pdf::PDFObject::createInteger(10) },
                                                                     { "Resources", D::createDictionaryObject({ { "Pattern", D::createDictionaryObject({ { "P0", zero } }) } }) } },
                                                          QByteArray("/Pattern cs /P0 scn 0 0 10 10 re f"));
            return D::createDictionaryObject({ { "Pattern", D::createDictionaryObject({ { "P0", zero }, { "P2", two } }) } });
        }, 200, 200);
    }

    /// (f) \p pageCount tagged pages [0 0 200 200] (ISO 32000-2, 14.7): each page "/P << /MCID 0 >> BDC 0 0 1 rg 10 10
    /// 50 20 re f EMC 100 100 20 20 re f" - three items (the marked content and its two paths); the structure tree
    /// Document -> one P per page (/Pg, /K 0), the parent tree /Nums [i [P_i]]
    static pdf::PDFDocumentPointer createTaggedPages(int pageCount)
    {
        pdf::PDFDocumentBuilder builder;
        const pdf::PDFObject root = pdf::PDFObject::createReference(builder.addObject(pdf::PDFObject()));
        const pdf::PDFObject documentElement = pdf::PDFObject::createReference(builder.addObject(pdf::PDFObject()));
        std::vector<pdf::PDFObject> elements;
        std::vector<pdf::PDFObject> numbers;
        for (int i = 0; i < pageCount; ++i)
        {
            const pdf::PDFObjectReference page = builder.appendPage(QRectF(0, 0, 200, 200));
            const pdf::PDFObject contents = D::addStreamObject(&builder, D::DictionaryEntries(), QByteArray("/P << /MCID 0 >> BDC 0 0 1 rg 10 10 50 20 re f EMC 100 100 20 20 re f\n"));
            const pdf::PDFObject element = D::addObject(&builder, D::createDictionaryObject({ { "Type", pdf::PDFObject::createName("StructElem") },
                                                                                               { "S", pdf::PDFObject::createName("P") },
                                                                                               { "P", documentElement },
                                                                                               { "Pg", pdf::PDFObject::createReference(page) },
                                                                                               { "K", pdf::PDFObject::createInteger(0) } }));
            builder.mergeTo(page, D::createDictionaryObject({ { "Resources", D::createDictionaryObject({ }) },
                                                              { "Contents", contents },
                                                              { "StructParents", pdf::PDFObject::createInteger(i) } }));
            elements.push_back(element);
            numbers.push_back(pdf::PDFObject::createInteger(i));
            numbers.push_back(D::createArrayObject({ element }));
        }
        const pdf::PDFObject parentTree = D::addObject(&builder, D::createDictionaryObject({ { "Nums", D::createArrayObject(std::move(numbers)) } }));
        builder.setObject(root.getReference(), D::createDictionaryObject({ { "Type", pdf::PDFObject::createName("StructTreeRoot") },
                                                                           { "K", D::createArrayObject({ documentElement }) },
                                                                           { "ParentTree", parentTree },
                                                                           { "ParentTreeNextKey", pdf::PDFObject::createInteger(pageCount) } }));
        builder.setObject(documentElement.getReference(), D::createDictionaryObject({ { "Type", pdf::PDFObject::createName("StructElem") },
                                                                                      { "S", pdf::PDFObject::createName("Document") },
                                                                                      { "P", root },
                                                                                      { "K", D::createArrayObject(std::move(elements)) } }));
        builder.mergeTo(builder.getCatalogReference(), D::createDictionaryObject({ { "MarkInfo", D::createDictionaryObject({ { "Marked", pdf::PDFObject::createBool(true) } }) },
                                                                                   { "StructTreeRoot", root } }));
        return pdf::PDFDocumentPointer(new pdf::PDFDocument(builder.build()));
    }
};

/// A canvas over a context of a registry of the parts a row needs, in a window
class ContentPerformanceFixture
{
public:
    enum class Parts
    {
        Canvas,     ///< The tool Select and the items (stage E1)
        Isolation,  ///< ... and the isolation, the service of the patterns (stage E4)
        Typing,     ///< ... and the tools of the text and typing (stage E2)
        All         ///< Every part of the tool (PDFAppEditContentBuiltins::registerAll)
    };

    explicit ContentPerformanceFixture(pdf::PDFDocumentPointer document, Parts parts = Parts::Canvas)
    {
        if (parts == Parts::All)
        {
            pdf::PDFAppEditContentBuiltins::registerAll(&registry);
        }
        else
        {
            pdf::PDFAppEditContentTools::registerParts(&registry);
            pdf::PDFAppEditContentItems::registerParts(&registry);
            if (parts == Parts::Isolation)
            {
                pdf::PDFAppEditContentIsolation::registerParts(&registry);
                pdf::PDFAppEditContentGroupCards::registerParts(&registry);
            }
            if (parts == Parts::Typing)
            {
                pdf::PDFAppEditContentTextTools::registerParts(&registry);
                pdf::PDFAppEditContentTextEdit::registerParts(&registry);
            }
        }
        context = new Context(std::move(document), pdf::PDFCMSPointer(), &registry, nullptr);
        window = new QWidget();
        QVBoxLayout* layout = new QVBoxLayout(window);
        canvas = new pdf::PDFAppEditContentCanvas(context, window);
        layout->addWidget(canvas, 1);
        window->resize(800, 800);
        window->show();
        isExposed = QTest::qWaitForWindowExposed(window);
    }

    ~ContentPerformanceFixture()
    {
        // The window with the canvas first (a part), then the context (order 2 of zadani_gui.md 4.14)
        pdf::PDFDeferredDeletion::retire(window.data());
        pdf::PDFDeferredDeletion::retire(context.data());
        pdf::PDFDeferredDeletion::flush();
    }

    static int timeout(int milliseconds = 30000) { return int(milliseconds * pdftest::AppDocumentFixture::getTimeoutFactor()); }

    /// Shows the page at one pixel per point (the corner 0 0 near the middle of the view) and waits for its container
    bool showPage(pdf::PDFInteger pageIndex)
    {
        QSignalSpy loaded(context.data(), &Context::containerChanged);
        context->setPage(pageIndex);
        if (!context->getContainer() && !loaded.wait(timeout()))
        {
            return false;
        }
        QCoreApplication::processEvents();
        view()->setZoom(72.0 / view()->logicalDpiX());
        view()->centerOn(QPointF(100.0, 100.0));
        view()->setFocus();
        context->getToolController()->activateSelectTool();
        QCoreApplication::processEvents();
        return context->getContainer() && context->isEditingAllowed();
    }

    pdf::PDFAppEditContentView* view() const { return canvas->getView(); }
    pdf::PDFAppEditContentScene* scene() const { return canvas->getScene(); }
    pdf::PDFContentEditSession* session() const { return context->getSession(); }

    /// The nodes of a kind of the shown container in the order of the content (at any depth)
    std::vector<NodeReference> nodes(Kind kind) const { return pdftest::ContentTestDocuments::findNodeReferences(context->getContainer(), kind); }

    /// The jobs of the scene are done (the pictures of the patterns)
    bool waitForJobs() const
    {
        return QTest::qWaitFor([this]() { return scene()->getDecodingCount() == 0; }, timeout());
    }

    /// Enters the cell of the fill pattern of \p node and waits for its container
    bool enterCell(const NodeReference& node)
    {
        context->requestIsolation(node);
        return QTest::qWaitFor([this]() { return context->getContainerKey().kind == pdf::PDFContentContainerKey::Kind::PatternCell && context->getContainer(); }, timeout());
    }

    /// Leaves every level of the isolation
    bool leaveAll()
    {
        context->requestLeaveIsolation(int(context->getIsolationPath().size()));
        return QTest::qWaitFor([this]() { return context->getContainerKey() == context->getPageKey() && context->getContainer(); }, timeout());
    }

    /// The scene drawn into a picture of one pixel per point of the page rectangle \p page (the row 0 of the picture
    /// is the bottom of the rectangle: the scene has y up), the jobs of the patterns done first
    QImage render(const QRectF& page)
    {
        const QSize size(int(page.width()), int(page.height()));
        for (int pass = 0; pass < 2; ++pass)
        {
            // The first pass asks for the pictures of the patterns, the second one draws them
            QImage image(size, QImage::Format_ARGB32_Premultiplied);
            image.fill(Qt::white);
            {
                QPainter painter(&image);
                scene()->render(&painter, QRectF(QPointF(0, 0), QSizeF(size)), page, Qt::IgnoreAspectRatio);
            }
            if (pass == 1 || !waitForJobs())
            {
                return image;
            }
            QCoreApplication::processEvents();
        }
        return QImage();
    }

    /// The color of the point of the page in a picture of render
    static QColor pixel(const QImage& image, const QRectF& page, const QPointF& point)
    {
        return image.pixelColor(int(point.x() - page.left()), int(point.y() - page.top()));
    }

    Registry registry;
    QPointer<Context> context;
    QPointer<QWidget> window;
    pdf::PDFAppEditContentCanvas* canvas = nullptr;
    bool isExposed = false;
};

/// The measurement (contract 8): the lines of PDF4QT_CONTENT_MEASURE, the median of 5 runs
class ContentPerformanceMeasure
{
public:
    ContentPerformanceMeasure() = delete;

    static constexpr int RUNS = 5;

    /// The file of the measurement; empty = the measurement rows have nothing to do
    static QString getFileName() { return qEnvironmentVariable("PDF4QT_CONTENT_MEASURE"); }

    /// The median of the times of the runs (milliseconds)
    static double getMedian(std::vector<double> times)
    {
        if (times.empty())
        {
            return -1.0;
        }
        std::sort(times.begin(), times.end());
        return times[times.size() / 2];
    }

    /// Appends "operation;document;milliseconds" to the file
    static void write(const QString& operation, const QString& document, double milliseconds)
    {
        QFile file(getFileName());
        if (file.open(QIODevice::Append | QIODevice::Text))
        {
            file.write(QStringLiteral("%1;%2;%3\n").arg(operation, document, QString::number(milliseconds, 'f', 1)).toUtf8());
        }
    }

    static double elapsed(const QElapsedTimer& timer) { return double(timer.nsecsElapsed()) / 1000000.0; }

    /// The whole viewport is painted now (the items of the visible part; the first show)
    static void paint(ContentPerformanceFixture& fixture)
    {
        fixture.view()->viewport()->repaint();
    }

    /// The events of an operation are processed and the parts of the viewport it changed are painted (as the window
    /// does it: only the regions the scene and the view marked)
    static void settle()
    {
        QCoreApplication::processEvents();
        QCoreApplication::processEvents();
    }

    /// A mouse event on the viewport at the pixel
    static void sendMouse(ContentPerformanceFixture& fixture, QEvent::Type type, const QPoint& position, Qt::MouseButton button, Qt::MouseButtons buttons)
    {
        QWidget* viewport = fixture.view()->viewport();
        QMouseEvent event(type, QPointF(position), viewport->mapToGlobal(QPointF(position)), button, buttons, Qt::NoModifier);
        QApplication::sendEvent(viewport, &event);
    }
};

class AppToolContentPerformanceTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    // The limits (K6)
    void complexPageLimits();

    // Count rows
    void firstShowBuildsEachItemOnce();
    void moveOneObjectRebuildsOne();
    void undoOfOneMoveRebuildsOne();
    void reorderOfOneObjectWalks();
    void zoomAndScrollBuildNothing();
    void dragOfManyUsesOutline();
    void complexPageFlag();
    void formUsesShareBudget();
    void patternCellEditRebuildsOnlyItsUsers();
    void otherCellChangeRebuildsOnlyItsUsers();
    void patternUsedInsideForm();
    void nestedPatternCountsAsUser();
    void nestedCellOfSessionShown();
    void patternUsersDoNotGrowWithPage();
    void pageChangeAfterPartialRebuild();
    void textLineIsOneItem();
    void taggedDocumentPageSwitch();

    // Measurement rows (PDF4QT_CONTENT_MEASURE only)
    void measureFirstShow();
    void measureDrag();
    void measureType();
    void measureRubberBand();
    void measureUndo();
    void measurePatternCell();
};

void AppToolContentPerformanceTest::complexPageLimits()
{
    // The limits of the complex page (zadani.md 12.1, QE.10) stay, until a measurement gives a reason to move one
    // and the owner decides (contract 8): a change of a constant fails here and is explained in the report
    QCOMPARE(pdf::PDFAppEditContentScene::COMPLEX_PAGE_OBJECTS, size_t(20000));
    QCOMPARE(pdf::PDFAppEditContentScene::COMPLEX_PAGE_PATH_SEGMENTS, size_t(500000));
    QCOMPARE(pdf::PDFAppEditContentScene::GESTURE_ITEM_LIMIT, 500);
}

void AppToolContentPerformanceTest::firstShowBuildsEachItemOnce()
{
    // Document (a), 2 000 rectangles: the first show builds each item once - 2 000 items, 2 000 builds. The page change
    // rebuilds at once (one full build of the scene, with no container yet: no item), the container comes from the worker
    // and one walk builds the items; so at most two walks and exactly one full build.
    using Documents = ContentPerformanceDocuments;
    ContentPerformanceFixture fixture(Documents::createRectangles(2000));
    QVERIFY(fixture.isExposed);
    pdf::PDFAppEditContentScene* scene = fixture.scene();
    const int builds = scene->getItemBuildCount();
    const int walks = scene->getWalkCount();
    const int fullBuilds = scene->getFullSynchronizeCount();
    QVERIFY(fixture.showPage(0));
    QCoreApplication::processEvents();

    QCOMPARE(scene->getContentItemCount(), 2000);
    QCOMPARE(scene->getItemBuildCount() - builds, 2000);
    QCOMPARE(scene->getFullSynchronizeCount() - fullBuilds, 1);
    QVERIFY2(scene->getWalkCount() - walks <= 2, qPrintable(QString::number(scene->getWalkCount() - walks)));
    QCOMPARE(scene->getBackdropBuildCount(), 0);
}

void AppToolContentPerformanceTest::moveOneObjectRebuildsOne()
{
    // A move of one of 2 000 rectangles (one command, as an arrow key of Select issues it): updateNodes walks the page
    // once (synchronize(false): the unchanged nodes are the same objects, their items stay) and the item of the moved
    // node takes the new version in place (updateNode of the path item) - one walk, no item built, no full build. (A
    // walk without the unchanged nodes was measured and dropped: the walk is a small part of a command, the session
    // takes the most of it - the report of the package.)
    using Documents = ContentPerformanceDocuments;
    ContentPerformanceFixture fixture(Documents::createRectangles(2000));
    QVERIFY(fixture.isExposed);
    QVERIFY(fixture.showPage(0));
    pdf::PDFAppEditContentScene* scene = fixture.scene();
    const std::vector<NodeReference> paths = fixture.nodes(Kind::Path);
    QCOMPARE(paths.size(), size_t(2000));
    pdf::PDFAppEditContentItem* moved = scene->findItem(paths[10]);
    pdf::PDFAppEditContentItem* other = scene->findItem(paths[11]);
    QVERIFY(moved && other);

    const int builds = scene->getItemBuildCount();
    const int walks = scene->getWalkCount();
    const int fullBuilds = scene->getFullSynchronizeCount();
    fixture.context->getSelection()->setNode(paths[10]);
    QVERIFY(fixture.context->execute(pdf::PDFContentCommandFactory::createTransform({ paths[10] }, QTransform::fromTranslate(1, 0))));
    QCoreApplication::processEvents();

    QCOMPARE(scene->getItemBuildCount() - builds, 0);
    QCOMPARE(scene->getFullSynchronizeCount() - fullBuilds, 0);
    QCOMPARE(scene->getWalkCount() - walks, 1);
    QCOMPARE(scene->findItem(paths[10]), moved);
    QCOMPARE(scene->findItem(paths[11]), other);

    // The item shows the new version: the moved rectangle (4 + 10 * 4, 4) is hit one point further right
    QVERIFY(moved->sceneBoundingRect().contains(QRectF(45, 4, 3, 3)));
    QCOMPARE(scene->getNodesAt(QPointF(47.5, 5.5), 0.1, false), std::vector<NodeReference>{ paths[10] });

    // A command, which adds a node (a group of two rectangles), walks the page once too: the group gets its item
    const int walksBeforeGroup = scene->getWalkCount();
    QVERIFY(fixture.context->execute(pdf::PDFContentCommandFactory::createGroup({ paths[0], paths[1] })));
    QCoreApplication::processEvents();
    QCOMPARE(scene->getWalkCount() - walksBeforeGroup, 1);
    QCOMPARE(scene->getContentItemCount(), 2001);
}

void AppToolContentPerformanceTest::undoOfOneMoveRebuildsOne()
{
    // Undo of that move: the same bound - one walk, the item of the node in place, no build, no full build
    using Documents = ContentPerformanceDocuments;
    ContentPerformanceFixture fixture(Documents::createRectangles(2000));
    QVERIFY(fixture.isExposed);
    QVERIFY(fixture.showPage(0));
    pdf::PDFAppEditContentScene* scene = fixture.scene();
    const std::vector<NodeReference> paths = fixture.nodes(Kind::Path);
    QVERIFY(fixture.context->execute(pdf::PDFContentCommandFactory::createTransform({ paths[10] }, QTransform::fromTranslate(1, 0))));
    QCoreApplication::processEvents();
    pdf::PDFAppEditContentItem* moved = scene->findItem(paths[10]);
    QVERIFY(moved);

    const int builds = scene->getItemBuildCount();
    const int walks = scene->getWalkCount();
    const int fullBuilds = scene->getFullSynchronizeCount();
    QVERIFY(fixture.session()->undo().has_value());
    QCoreApplication::processEvents();

    QCOMPARE(scene->getItemBuildCount() - builds, 0);
    QCOMPARE(scene->getFullSynchronizeCount() - fullBuilds, 0);
    QCOMPARE(scene->getWalkCount() - walks, 1);
    QCOMPARE(scene->findItem(paths[10]), moved);
    QCOMPARE(scene->getContentItemCount(), 2000);
    QVERIFY(moved->sceneBoundingRect().contains(QRectF(44, 4, 3, 3)));
    QCOMPARE(scene->getNodesAt(QPointF(44.5, 5.5), 0.1, false), std::vector<NodeReference>{ paths[10] });
}

void AppToolContentPerformanceTest::reorderOfOneObjectWalks()
{
    // Bring to Front of the first of 2 000 rectangles changes only that node - its place in the order: the page is
    // walked once and the item gets the topmost z value (the
    // order of the content, ISO 32000-2, 8.2: what comes later paints over what comes earlier); the point, where the
    // rectangle 0 and the rectangle moved over it overlap, hits the rectangle 0 first afterwards
    using Documents = ContentPerformanceDocuments;
    ContentPerformanceFixture fixture(Documents::createRectangles(2000));
    QVERIFY(fixture.isExposed);
    QVERIFY(fixture.showPage(0));
    pdf::PDFAppEditContentScene* scene = fixture.scene();
    const std::vector<NodeReference> paths = fixture.nodes(Kind::Path);

    // The rectangle 1 (8 4 3 3) moved onto the rectangle 0 (4 4 3 3) by 2 points: they overlap in 6 4 1 3
    QVERIFY(fixture.context->execute(pdf::PDFContentCommandFactory::createTransform({ paths[1] }, QTransform::fromTranslate(-2, 0))));
    QCoreApplication::processEvents();
    QCOMPARE(scene->getNodesAt(QPointF(6.5, 5.5), 0.1, false).front(), paths[1]);

    const int walks = scene->getWalkCount();
    QVERIFY(fixture.context->execute(pdf::PDFContentCommandFactory::createReorder({ paths[0] }, NodeReference{ paths[0].container, fixture.context->getContainer()->getRoot()->getId() }, -1,
                                                                                pdf::PDFContentCommandFactory::ReorderMode::KeepLayerAndTag)));
    QCoreApplication::processEvents();
    QCOMPARE(scene->getWalkCount() - walks, 1);
    QCOMPARE(scene->getNodesAt(QPointF(6.5, 5.5), 0.1, false).front(), paths[0]);
    qreal topmost = 0.0;
    for (const NodeReference& path : paths)
    {
        topmost = qMax(topmost, scene->findItem(path)->zValue());
    }
    QCOMPARE(scene->findItem(paths[0])->zValue(), topmost);
}

void AppToolContentPerformanceTest::zoomAndScrollBuildNothing()
{
    // One zoom step and a scroll by a viewport change what is painted, not the items: no build, no walk
    using Documents = ContentPerformanceDocuments;
    ContentPerformanceFixture fixture(Documents::createRectangles(2000));
    QVERIFY(fixture.isExposed);
    QVERIFY(fixture.showPage(0));
    pdf::PDFAppEditContentScene* scene = fixture.scene();
    pdf::PDFAppEditContentView* view = fixture.view();
    ContentPerformanceMeasure::paint(fixture);

    const int builds = scene->getItemBuildCount();
    const int walks = scene->getWalkCount();
    view->setZoom(view->getZoom() * 2.0);
    QCoreApplication::processEvents();
    ContentPerformanceMeasure::paint(fixture);
    view->horizontalScrollBar()->setValue(view->horizontalScrollBar()->value() + view->viewport()->width());
    view->verticalScrollBar()->setValue(view->verticalScrollBar()->value() + view->viewport()->height());
    QCoreApplication::processEvents();
    ContentPerformanceMeasure::paint(fixture);
    QCoreApplication::processEvents();

    QCOMPARE(scene->getItemBuildCount() - builds, 0);
    QCOMPARE(scene->getWalkCount() - walks, 0);
    QCOMPARE(scene->getContentItemCount(), 2000);
}

void AppToolContentPerformanceTest::dragOfManyUsesOutline()
{
    // zadani_gui.md 4.24: a drag of more than GESTURE_ITEM_LIMIT (500) items shows the common outline only - all 2 000
    // selected: outline only, and the steps of the drag build no item; 400 selected (under the limit): the items move
    using Documents = ContentPerformanceDocuments;
    ContentPerformanceFixture fixture(Documents::createRectangles(2000));
    QVERIFY(fixture.isExposed);
    QVERIFY(fixture.showPage(0));
    pdf::PDFAppEditContentScene* scene = fixture.scene();
    const std::vector<NodeReference> paths = fixture.nodes(Kind::Path);
    QCOMPARE(paths.size(), size_t(2000));

    // The rectangle 0 (4 4 3 3) is selected in both cases; the drag starts at its middle
    const QPoint from = fixture.view()->mapFromScene(QPointF(5.5, 5.5));
    const QPoint to = from + QPoint(30, 20);
    for (const size_t selected : { size_t(2000), size_t(400) })
    {
        fixture.context->getSelection()->setNodes(std::vector<NodeReference>(paths.begin(), paths.begin() + selected));
        QCoreApplication::processEvents();
        const int builds = scene->getItemBuildCount();
        ContentPerformanceMeasure::sendMouse(fixture, QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton);
        for (int step = 1; step <= 5; ++step)
        {
            ContentPerformanceMeasure::sendMouse(fixture, QEvent::MouseMove, from + (to - from) * step / 5, Qt::NoButton, Qt::LeftButton);
        }
        QCoreApplication::processEvents();
        QVERIFY(scene->isGestureActive());
        QCOMPARE(scene->isGestureOutlineOnly(), selected > size_t(pdf::PDFAppEditContentScene::GESTURE_ITEM_LIMIT));
        QCOMPARE(scene->getItemBuildCount() - builds, 0);

        // The release is one command; its items take their new version in place
        ContentPerformanceMeasure::sendMouse(fixture, QEvent::MouseButtonRelease, to, Qt::LeftButton, Qt::NoButton);
        QCoreApplication::processEvents();
        QVERIFY(!scene->isGestureActive());
        QCOMPARE(scene->getItemBuildCount() - builds, 0);
        QVERIFY(fixture.session()->undo().has_value());
        QCoreApplication::processEvents();
    }
}

void AppToolContentPerformanceTest::complexPageFlag()
{
    // QE.10: a page is complex ABOVE the limits - PDFAppEditContentContext::isComplexPage compares by '>' (20 000
    // nodes and 500 000 segments are not complex, one more is). The scene follows the rule; its seam forces the flag
    // (a page of 20 001 items is not built by a count row) and a complex page drags one object by the outline.
    using Limits = pdf::PDFAppEditContentScene;
    pdf::PDFContentDisplayCounts counts;
    counts.nodeCount = Limits::COMPLEX_PAGE_OBJECTS;
    counts.pathSegmentCount = Limits::COMPLEX_PAGE_PATH_SEGMENTS;
    QVERIFY(!Context::isComplexPage(counts));
    counts.nodeCount = Limits::COMPLEX_PAGE_OBJECTS + 1;
    QVERIFY(Context::isComplexPage(counts));
    counts.nodeCount = Limits::COMPLEX_PAGE_OBJECTS;
    counts.pathSegmentCount = Limits::COMPLEX_PAGE_PATH_SEGMENTS + 1;
    QVERIFY(Context::isComplexPage(counts));

    // Document (a) of 2 000 rectangles is not complex; forced complex, a drag of one object shows the outline
    ContentPerformanceFixture fixture(ContentPerformanceDocuments::createRectangles(2000));
    QVERIFY(fixture.isExposed);
    QVERIFY(fixture.showPage(0));
    pdf::PDFAppEditContentScene* scene = fixture.scene();
    QVERIFY(!scene->isComplexPage());
    const std::vector<NodeReference> paths = fixture.nodes(Kind::Path);
    scene->setGestureTransform({ paths[0] }, QTransform::fromTranslate(5, 0));
    QVERIFY(!scene->isGestureOutlineOnly());
    scene->clearGestureTransform();

    scene->setComplexPageForced(true);
    QVERIFY(scene->isComplexPage());
    scene->setGestureTransform({ paths[0] }, QTransform::fromTranslate(5, 0));
    QVERIFY(scene->isGestureOutlineOnly());
    scene->clearGestureTransform();

    scene->setComplexPageForced(std::nullopt);
    QVERIFY(!scene->isComplexPage());
}

void AppToolContentPerformanceTest::formUsesShareBudget()
{
    // R6-1: document (d), 300 uses of a form of ten squares; all forms of the page share one budget of items. With the
    // budget lowered to 1 000 there are never more than 1 000 items of forms, each built use has its ten items, and the
    // uses beyond the budget keep the outline of their box (no items, form version 0)
    using Documents = ContentPerformanceDocuments;
    ContentPerformanceFixture fixture(Documents::createFormUses(300));
    QVERIFY(fixture.isExposed);
    QVERIFY(fixture.showPage(0));
    pdf::PDFAppEditContentScene* scene = fixture.scene();
    QTRY_VERIFY_WITH_TIMEOUT(scene->getFormItemCount() > 0, ContentPerformanceFixture::timeout());

    scene->setFormItemBudget(1000);
    QVERIFY2(scene->getFormItemCount() <= size_t(1000), qPrintable(QString::number(scene->getFormItemCount())));
    int built = 0;
    int outlines = 0;
    for (const NodeReference& use : fixture.nodes(Kind::FormUse))
    {
        const pdf::PDFAppEditContentFormItem* item = dynamic_cast<const pdf::PDFAppEditContentFormItem*>(scene->findItem(use));
        QVERIFY(item);
        if (item->getFormVersion() != 0)
        {
            QCOMPARE(item->childItems().size(), qsizetype(10));
            ++built;
        }
        else
        {
            QVERIFY(item->childItems().isEmpty());
            ++outlines;
        }
    }
    QCOMPARE(built + outlines, 300);
    QVERIFY(built > 0 && outlines > 0);
    QCOMPARE(scene->getFormItemCount(), size_t(built * 10));
}

void AppToolContentPerformanceTest::patternCellEditRebuildsOnlyItsUsers()
{
    // R20-12: document (e) - /P0 (five red squares in its cell) fills one rectangle, /P1 fills 50, 50 are plain. Inside
    // the cell of /P0 the page is the backdrop (101 items); a command on one object of the cell makes again only the
    // one item of the backdrop painted with /P0 (not all 101), the item of the changed object of the cell takes its
    // new version in place, and nothing is built from scratch
    using Documents = ContentPerformanceDocuments;
    ContentPerformanceFixture fixture(Documents::createPatterns(5, 50), ContentPerformanceFixture::Parts::Isolation);
    QVERIFY(fixture.isExposed);
    QVERIFY(fixture.showPage(0));
    pdf::PDFAppEditContentScene* scene = fixture.scene();
    const std::vector<NodeReference> pagePaths = fixture.nodes(Kind::Path);
    QCOMPARE(pagePaths.size(), size_t(101));
    QVERIFY(fixture.enterCell(pagePaths.front()));
    QCoreApplication::processEvents();
    const std::vector<NodeReference> cellPaths = fixture.nodes(Kind::Path);
    QCOMPARE(cellPaths.size(), size_t(5));
    QCOMPARE(scene->getContentItemCount(), 5 + 101);

    const int builds = scene->getItemBuildCount();
    const int backdropBuilds = scene->getBackdropBuildCount();
    const int fullBuilds = scene->getFullSynchronizeCount();
    QVERIFY(fixture.context->execute(pdf::PDFContentCommandFactory::createTransform({ cellPaths[0] }, QTransform::fromTranslate(1, 0))));
    QCoreApplication::processEvents();

    QCOMPARE(scene->getBackdropBuildCount() - backdropBuilds, 1);
    QVERIFY2(scene->getItemBuildCount() - builds - 1 <= 1, qPrintable(QString::number(scene->getItemBuildCount() - builds)));
    QCOMPARE(scene->getFullSynchronizeCount() - fullBuilds, 0);
    QCOMPARE(scene->getContentItemCount(), 5 + 101);

    // Undo inside of the cell: the same
    const int undoBackdropBuilds = scene->getBackdropBuildCount();
    QVERIFY(fixture.session()->undo().has_value());
    QCoreApplication::processEvents();
    QCOMPARE(scene->getBackdropBuildCount() - undoBackdropBuilds, 1);
    QCOMPARE(scene->getFullSynchronizeCount() - fullBuilds, 0);
}

void AppToolContentPerformanceTest::otherCellChangeRebuildsOnlyItsUsers()
{
    // R20-12: the cell of /P1 changed while the page is shown (a step made inside of the cell, undone on the page): only
    // the 50 items of the page painted with /P1 are made again, not all 101, and no full build
    using Documents = ContentPerformanceDocuments;
    ContentPerformanceFixture fixture(Documents::createPatterns(5, 50), ContentPerformanceFixture::Parts::Isolation);
    QVERIFY(fixture.isExposed);
    QVERIFY(fixture.showPage(0));
    pdf::PDFAppEditContentScene* scene = fixture.scene();
    const std::vector<NodeReference> pagePaths = fixture.nodes(Kind::Path);
    QCOMPARE(pagePaths.size(), size_t(101));

    // The second path of the page is the first one filled with /P1
    QVERIFY(fixture.enterCell(pagePaths[1]));
    const std::vector<NodeReference> cellPaths = fixture.nodes(Kind::Path);
    QCOMPARE(cellPaths.size(), size_t(1));
    QVERIFY(fixture.context->execute(pdf::PDFContentCommandFactory::createTransform({ cellPaths[0] }, QTransform::fromTranslate(1, 0))));
    QVERIFY(fixture.leaveAll());
    QCoreApplication::processEvents();
    QCOMPARE(scene->getContentItemCount(), 101);
    const pdf::PDFAppEditContentItem* plain = scene->findItem(pagePaths.back());
    const pdf::PDFAppEditContentItem* zeroUser = scene->findItem(pagePaths.front());
    QVERIFY(plain && zeroUser);

    const int builds = scene->getItemBuildCount();
    const int fullBuilds = scene->getFullSynchronizeCount();
    QVERIFY(fixture.session()->undo().has_value());
    QCoreApplication::processEvents();

    QCOMPARE(scene->getItemBuildCount() - builds, 50);
    QCOMPARE(scene->getFullSynchronizeCount() - fullBuilds, 0);
    QCOMPARE(scene->getContentItemCount(), 101);
    QCOMPARE(scene->findItem(pagePaths.back()), plain);
    QCOMPARE(scene->findItem(pagePaths.front()), zeroUser);
    for (size_t i = 1; i <= 50; ++i)
    {
        const pdf::PDFAppEditContentItem* item = scene->findItem(pagePaths[i]);
        QVERIFY(item && item->isVisible() && item->zValue() == qreal(i));
    }
}

void AppToolContentPerformanceTest::patternUsedInsideForm()
{
    // R20-12 and the forms: /P0 fills the rectangle of the page and the square inside of /Fm, which the page uses twice.
    // Inside the cell of /P0 a command makes again the three items painted with /P0 - the page item and the item of
    // the form in each use (all in the backdrop) - and nothing else
    using Documents = ContentPerformanceDocuments;
    ContentPerformanceFixture fixture(Documents::createPatternInForm(), ContentPerformanceFixture::Parts::Isolation);
    QVERIFY(fixture.isExposed);
    QVERIFY(fixture.showPage(0));
    pdf::PDFAppEditContentScene* scene = fixture.scene();
    QTRY_COMPARE_WITH_TIMEOUT(scene->getFormItemCount(), size_t(2), ContentPerformanceFixture::timeout());
    const std::vector<NodeReference> pagePaths = fixture.nodes(Kind::Path);
    QCOMPARE(pagePaths.size(), size_t(2));
    QVERIFY(fixture.enterCell(pagePaths.front()));
    QTRY_COMPARE_WITH_TIMEOUT(scene->getFormItemCount(), size_t(2), ContentPerformanceFixture::timeout());
    QCoreApplication::processEvents();
    const std::vector<NodeReference> cellPaths = fixture.nodes(Kind::Path);
    QCOMPARE(cellPaths.size(), size_t(1));

    // The pictures of the patterns are painted in a worker by the painter of the renderer, whose state is restored before
    // its QPainter ends (no warning of an unbalanced save / restore). F1: the tiles show the cell as the session has it.
    // The red square of the cell (0 0 10 10, the whole cell) moved by 5 covers x 5 ... 10 of each cell (the /BBox cuts
    // it): the use of /Fm moved by 50 paints the cell at the form space, so the page points (52, 5) and (57, 5) are the
    // cell points (2, 5) - now empty, the white paper - and (7, 5) - red; the rectangle of the page at (102, 102) and
    // (107, 102) the same.
    QTest::failOnWarning(QRegularExpression(QStringLiteral("save/restore|saved states")));
    const QRectF page(0, 0, 200, 200);
    const QColor tile = ContentPerformanceFixture::pixel(fixture.render(page), page, QPointF(52, 5));
    QVERIFY2(tile.red() > tile.green() + 50, qPrintable(tile.name()));
    const int builds = scene->getItemBuildCount();
    const int backdropBuilds = scene->getBackdropBuildCount();
    const int fullBuilds = scene->getFullSynchronizeCount();
    QVERIFY(fixture.context->execute(pdf::PDFContentCommandFactory::createTransform({ cellPaths[0] }, QTransform::fromTranslate(5, 0))));
    QCoreApplication::processEvents();
    const QImage moved = fixture.render(page);
    for (const QPointF& point : { QPointF(52.5, 5.5), QPointF(102.5, 102.5) })
    {
        const QColor empty = ContentPerformanceFixture::pixel(moved, page, point);
        QVERIFY2(empty.red() > 200 && empty.green() > 200 && empty.blue() > 200, qPrintable(empty.name()));
        const QColor red = ContentPerformanceFixture::pixel(moved, page, point + QPointF(5, 0));
        QVERIFY2(red.red() > red.green() + 50, qPrintable(red.name()));
    }

    QCOMPARE(scene->getBackdropBuildCount() - backdropBuilds, 3);
    QCOMPARE(scene->getItemBuildCount() - builds, 3);
    QCOMPARE(scene->getFullSynchronizeCount() - fullBuilds, 0);
    QCOMPARE(scene->getFormItemCount(), size_t(2));
}

void AppToolContentPerformanceTest::nestedPatternCountsAsUser()
{
    // The cell of /P2 paints with /P0: a change of the cell of /P0 changes what /P2 draws too, so the square filled with
    // /P2 is a user of /P0 as well (the scene does not walk the cells; a cell with patterns or forms in its resources
    // counts as a user) - inside the cell of /P0 a command makes again two items of the backdrop, not the plain square
    using Documents = ContentPerformanceDocuments;
    ContentPerformanceFixture fixture(Documents::createNestedPatterns(), ContentPerformanceFixture::Parts::Isolation);
    QVERIFY(fixture.isExposed);
    QVERIFY(fixture.showPage(0));
    pdf::PDFAppEditContentScene* scene = fixture.scene();
    const std::vector<NodeReference> pagePaths = fixture.nodes(Kind::Path);
    QCOMPARE(pagePaths.size(), size_t(3));
    QVERIFY(fixture.enterCell(pagePaths.front()));
    QCoreApplication::processEvents();
    const std::vector<NodeReference> cellPaths = fixture.nodes(Kind::Path);
    QCOMPARE(cellPaths.size(), size_t(1));

    const int backdropBuilds = scene->getBackdropBuildCount();
    const int fullBuilds = scene->getFullSynchronizeCount();
    QVERIFY(fixture.context->execute(pdf::PDFContentCommandFactory::createTransform({ cellPaths[0] }, QTransform::fromTranslate(1, 0))));
    QCoreApplication::processEvents();
    QCOMPARE(scene->getBackdropBuildCount() - backdropBuilds, 2);
    QCOMPARE(scene->getFullSynchronizeCount() - fullBuilds, 0);
}

void AppToolContentPerformanceTest::nestedCellOfSessionShown()
{
    // The nested cell (FX38): the cell of /P2 fills itself with /P0 (createNestedPatterns; the cells [0 0 10 10], the
    // steps 10, the matrices the identity, so a cell of either pattern on the page starts at a multiple of 10). Inside
    // the cell of /P0 its red square [0 0 10 10] moved by 5 covers x 5 ... 10 of each cell (the /BBox cuts it): the tile
    // of /P0 (the square of the page 10 ... 30) AND the tile of /P2 drawing /P0 (the square 40 ... 60) show it before
    // Apply - the page x 42.5 (a cell x 2.5) is the white paper, x 47.5 red. A cell, which the session has only loaded,
    // is painted from the document: entering the cell writes nothing (getSessionCellWriteCount). Undo: red again.
    using Documents = ContentPerformanceDocuments;
    ContentPerformanceFixture fixture(Documents::createNestedPatterns(), ContentPerformanceFixture::Parts::Isolation);
    QVERIFY(fixture.isExposed);
    QVERIFY(fixture.showPage(0));
    pdf::PDFAppEditContentScene* scene = fixture.scene();
    const std::vector<NodeReference> pagePaths = fixture.nodes(Kind::Path);
    QCOMPARE(pagePaths.size(), size_t(3));
    QVERIFY(fixture.enterCell(pagePaths.front()));
    QCoreApplication::processEvents();
    QCOMPARE(scene->getSessionCellWriteCount(), 0);
    const std::vector<NodeReference> cellPaths = fixture.nodes(Kind::Path);
    QCOMPARE(cellPaths.size(), size_t(1));

    const QRectF page(0, 0, 200, 200);
    const auto isRed = [](const QColor& color) { return color.red() > color.green() + 50 && color.red() > color.blue() + 50; };
    const auto isWhite = [](const QColor& color) { return color.red() > 200 && color.green() > 200 && color.blue() > 200; };
    QTRY_VERIFY_WITH_TIMEOUT(isRed(ContentPerformanceFixture::pixel(fixture.render(page), page, QPointF(42.5, 12.5))), ContentPerformanceFixture::timeout());

    QVERIFY(fixture.context->execute(pdf::PDFContentCommandFactory::createTransform({ cellPaths[0] }, QTransform::fromTranslate(5, 0))));
    QCoreApplication::processEvents();
    QTRY_VERIFY_WITH_TIMEOUT(isWhite(ContentPerformanceFixture::pixel(fixture.render(page), page, QPointF(42.5, 12.5))), ContentPerformanceFixture::timeout());
    const QImage moved = fixture.render(page);
    for (const qreal x : { 12.5, 42.5 })
    {
        QVERIFY2(isWhite(ContentPerformanceFixture::pixel(moved, page, QPointF(x, 12.5))), qPrintable(QString::number(x)));
        QVERIFY2(isRed(ContentPerformanceFixture::pixel(moved, page, QPointF(x + 5.0, 12.5))), qPrintable(QString::number(x)));
    }
    QCOMPARE(scene->getSessionCellWriteCount(), 1);

    QVERIFY(fixture.session()->undo().has_value());
    QCoreApplication::processEvents();
    QTRY_VERIFY_WITH_TIMEOUT(isRed(ContentPerformanceFixture::pixel(fixture.render(page), page, QPointF(42.5, 12.5))), ContentPerformanceFixture::timeout());
}

void AppToolContentPerformanceTest::patternUsersDoNotGrowWithPage()
{
    // R36-5 (contract 8, a counter row): a command inside of the cell of /P0 looks only at the users of the patterns,
    // whose cells reach the changed cell - the one item filled with /P0 - from the map of the users, whatever the number
    // of the other items of the page (50 or 500 squares of /P1 and as many plain ones); the cell of the session is
    // written once per version of its container, also when more jobs ask for it
    using Documents = ContentPerformanceDocuments;
    for (const int others : { 50, 500 })
    {
        ContentPerformanceFixture fixture(Documents::createPatterns(5, others), ContentPerformanceFixture::Parts::Isolation);
        QVERIFY(fixture.isExposed);
        QVERIFY(fixture.showPage(0));
        pdf::PDFAppEditContentScene* scene = fixture.scene();
        const std::vector<NodeReference> pagePaths = fixture.nodes(Kind::Path);
        QCOMPARE(pagePaths.size(), size_t(1 + 2 * others));
        QVERIFY(fixture.enterCell(pagePaths.front()));
        QCoreApplication::processEvents();
        const std::vector<NodeReference> cellPaths = fixture.nodes(Kind::Path);
        QCOMPARE(cellPaths.size(), size_t(5));

        const int visits = scene->getPatternUserVisitCount();
        const int writes = scene->getSessionCellWriteCount();
        QVERIFY(fixture.context->execute(pdf::PDFContentCommandFactory::createTransform({ cellPaths[0] }, QTransform::fromTranslate(1, 0))));
        QCoreApplication::processEvents();
        QCOMPARE(scene->getPatternUserVisitCount() - visits, 1);
        QCOMPARE(scene->getSessionCellWriteCount() - writes, 1);

        QVERIFY(fixture.context->execute(pdf::PDFContentCommandFactory::createTransform({ cellPaths[1] }, QTransform::fromTranslate(1, 0))));
        QCoreApplication::processEvents();
        QCOMPARE(scene->getPatternUserVisitCount() - visits, 2);
        QCOMPARE(scene->getSessionCellWriteCount() - writes, 2);
    }
}

void AppToolContentPerformanceTest::pageChangeAfterPartialRebuild()
{
    // The backdrop shows the version of the page it was built of: after a partial rebuild (a command inside the cell
    // of /P0) a command on the page (a plain blue rectangle moved to the empty area 150 60) is shown by the backdrop -
    // its version logic is intact. The moved rectangle is blue there (dimmed by the backdrop: more blue than red), the
    // place is white before.
    using Documents = ContentPerformanceDocuments;
    ContentPerformanceFixture fixture(Documents::createPatterns(5, 4), ContentPerformanceFixture::Parts::Isolation);
    QVERIFY(fixture.isExposed);
    QVERIFY(fixture.showPage(0));
    pdf::PDFAppEditContentScene* scene = fixture.scene();
    const std::vector<NodeReference> pagePaths = fixture.nodes(Kind::Path);
    QCOMPARE(pagePaths.size(), size_t(9));
    const NodeReference plain = pagePaths.back();
    QVERIFY(fixture.enterCell(pagePaths.front()));
    const std::vector<NodeReference> cellPaths = fixture.nodes(Kind::Path);
    QVERIFY(fixture.context->execute(pdf::PDFContentCommandFactory::createTransform({ cellPaths[0] }, QTransform::fromTranslate(1, 0))));
    QCoreApplication::processEvents();

    // The last plain rectangle (4 x 4 grid of 2 columns: 64 114 3 3) moved by 90 -50: 154 64 3 3
    const QRectF page(0, 0, 200, 200);
    const QPointF target(155.5, 65.5);
    const QColor before = ContentPerformanceFixture::pixel(fixture.render(page), page, target);
    QCOMPARE(before.rgb(), qRgb(255, 255, 255));
    const int fullBuilds = scene->getFullSynchronizeCount();
    QString errorText;
    QVERIFY2(fixture.session()->execute(pdf::PDFContentCommandFactory::createTransform({ plain }, QTransform::fromTranslate(90, -50)), &errorText), qPrintable(errorText));
    QCoreApplication::processEvents();
    const QColor after = ContentPerformanceFixture::pixel(fixture.render(page), page, target);
    QVERIFY2(after.blue() > after.red() + 50, qPrintable(after.name()));
    QCOMPARE(scene->getFullSynchronizeCount() - fullBuilds, 0);
    QCOMPARE(fixture.context->getContainerKey().kind, pdf::PDFContentContainerKey::Kind::PatternCell);
}

void AppToolContentPerformanceTest::textLineIsOneItem()
{
    // Document (c), 500 one-line texts in a Type 3 font: one item per text object, no item per glyph (the glyph paths
    // are built at the first paint of a line, inside of its item). Typing in one text builds no item of the page: the
    // typed text has its glyphs in the model of the editor - that one line (four glyphs), not the page.
    using Documents = ContentPerformanceDocuments;
    ContentPerformanceFixture fixture(Documents::createTexts(500), ContentPerformanceFixture::Parts::Typing);
    QVERIFY(fixture.isExposed);
    QVERIFY(fixture.showPage(0));
    pdf::PDFAppEditContentScene* scene = fixture.scene();
    QCOMPARE(scene->getContentItemCount(), 500);
    QCOMPARE(scene->getItemBuildCount(), 500);
    const std::vector<NodeReference> texts = fixture.nodes(Kind::TextObject);
    QCOMPARE(texts.size(), size_t(500));
    for (const NodeReference& text : texts)
    {
        const pdf::PDFAppEditContentItem* item = scene->findItem(text);
        QVERIFY(item && item->childItems().isEmpty());
    }

    const int builds = scene->getItemBuildCount();
    const int fullBuilds = scene->getFullSynchronizeCount();
    fixture.context->getSelection()->setNode(texts[7]);
    QVERIFY(fixture.context->getToolController()->activateEditorTool(texts[7]));
    pdf::PDFAppEditContentTextEditor* editor = pdf::PDFAppEditContentTextEditor::get(fixture.context);
    QVERIFY(editor && editor->isTyping());
    QVERIFY(scene->isTyping());
    QCOMPARE(editor->getModel().getItemCount(), size_t(4));
    QCOMPARE(scene->getItemBuildCount() - builds, 0);
    QCOMPARE(scene->getFullSynchronizeCount() - fullBuilds, 0);
    QCOMPARE(scene->getContentItemCount(), 500);
}

void AppToolContentPerformanceTest::taggedDocumentPageSwitch()
{
    // Document (f), 50 tagged pages of three items each: another page builds the three items of that page once (one
    // full build of the scene at the page change, the items when its container comes) - never the items of other pages
    using Documents = ContentPerformanceDocuments;
    ContentPerformanceFixture fixture(Documents::createTaggedPages(50));
    QVERIFY(fixture.isExposed);
    QVERIFY(fixture.showPage(0));
    pdf::PDFAppEditContentScene* scene = fixture.scene();
    QCOMPARE(scene->getContentItemCount(), 3);

    for (const pdf::PDFInteger pageIndex : { pdf::PDFInteger(1), pdf::PDFInteger(37) })
    {
        const int builds = scene->getItemBuildCount();
        const int fullBuilds = scene->getFullSynchronizeCount();
        const int walks = scene->getWalkCount();
        QVERIFY(fixture.showPage(pageIndex));
        QCoreApplication::processEvents();
        QCOMPARE(fixture.context->getPageIndex(), pageIndex);
        QCOMPARE(scene->getContentItemCount(), 3);
        QCOMPARE(scene->getItemBuildCount() - builds, 3);
        QCOMPARE(scene->getFullSynchronizeCount() - fullBuilds, 1);
        QVERIFY2(scene->getWalkCount() - walks <= 2, qPrintable(QString::number(scene->getWalkCount() - walks)));
    }
}

void AppToolContentPerformanceTest::measureFirstShow()
{
    // Measurement only (no assertion): the first show of a page - from the page asked for to its items built and the
    // viewport painted - on documents (a) - (d), (f) at 0.5x, 1x, 2x of the limits, the median of 5 runs
    if (ContentPerformanceMeasure::getFileName().isEmpty())
    {
        return;
    }

    using Documents = ContentPerformanceDocuments;
    using Measure = ContentPerformanceMeasure;
    struct Case
    {
        QString name;
        std::function<pdf::PDFDocumentPointer()> create;
        ContentPerformanceFixture::Parts parts = ContentPerformanceFixture::Parts::Canvas;
    };
    std::vector<Case> cases;
    for (const int count : { 10000, 20000, 40000 })
    {
        cases.push_back(Case{ QStringLiteral("rectangles-%1").arg(count), [count]() { return Documents::createRectangles(count); } });
    }
    for (const int segments : { 250000, 500000, 1000000 })
    {
        cases.push_back(Case{ QStringLiteral("segments-%1").arg(segments), [segments]() { return Documents::createPaths(segments); } });
    }
    for (const int lines : { 2500, 5000, 10000 })
    {
        cases.push_back(Case{ QStringLiteral("texts-%1").arg(lines), [lines]() { return Documents::createTexts(lines); } });
    }
    for (const int uses : { 1000, 2000, 4000 })
    {
        cases.push_back(Case{ QStringLiteral("forms-%1x10").arg(uses), [uses]() { return Documents::createFormUses(uses); } });
    }
    cases.push_back(Case{ QStringLiteral("rectangles-20000-all-parts"), []() { return Documents::createRectangles(20000); }, ContentPerformanceFixture::Parts::All });

    for (const Case& item : cases)
    {
        const pdf::PDFDocumentPointer document = item.create();
        std::vector<double> times;
        std::vector<double> paintTimes;
        std::vector<double> formTimes;
        for (int run = 0; run < Measure::RUNS; ++run)
        {
            ContentPerformanceFixture fixture(document, item.parts);
            QVERIFY(fixture.isExposed);
            QElapsedTimer timer;
            timer.start();
            QVERIFY(fixture.showPage(0));
            Measure::paint(fixture);
            times.push_back(Measure::elapsed(timer));

            // One more paint of the whole viewport (the items exist, their caches are made)
            QElapsedTimer paintTimer;
            paintTimer.start();
            Measure::paint(fixture);
            paintTimes.push_back(Measure::elapsed(paintTimer));

            // The forms are built when their containers come (R6-1): until the budget is used (a use costs the nodes of
            // the form, its root and its state runs included: the last uses stop a few items under the budget) or all
            // uses are built
            if (item.name.startsWith(QLatin1String("forms")))
            {
                const size_t expected = qMin<size_t>(pdf::PDFAppEditContentScene::FORM_ITEM_BUDGET, size_t(fixture.nodes(Kind::FormUse).size()) * 10);
                QVERIFY(QTest::qWaitFor([&fixture, expected]() { return fixture.scene()->getFormItemCount() + 100 > expected; }, ContentPerformanceFixture::timeout()));
                Measure::paint(fixture);
                formTimes.push_back(Measure::elapsed(timer));
            }
        }
        Measure::write(QStringLiteral("firstShow"), item.name, Measure::getMedian(times));
        Measure::write(QStringLiteral("repaintViewport"), item.name, Measure::getMedian(paintTimes));
        if (!formTimes.empty())
        {
            Measure::write(QStringLiteral("firstShowWithForms"), item.name, Measure::getMedian(formTimes));
        }
    }

    // Document (f): a switch to another page of 500 / 1 000 / 2 000 tagged pages, with every part of the tool (the
    // services of the structure and of the layers)
    for (const int pages : { 500, 1000, 2000 })
    {
        const pdf::PDFDocumentPointer document = Documents::createTaggedPages(pages);
        ContentPerformanceFixture fixture(document, ContentPerformanceFixture::Parts::All);
        QVERIFY(fixture.isExposed);
        QElapsedTimer openTimer;
        openTimer.start();
        QVERIFY(fixture.showPage(0));
        Measure::paint(fixture);
        Measure::write(QStringLiteral("firstShow"), QStringLiteral("tagged-%1-all-parts").arg(pages), Measure::elapsed(openTimer));
        std::vector<double> times;
        for (int run = 0; run < Measure::RUNS; ++run)
        {
            QElapsedTimer timer;
            timer.start();
            QVERIFY(fixture.showPage(pdf::PDFInteger((run + 1) * pages / (Measure::RUNS + 1))));
            Measure::paint(fixture);
            QCoreApplication::processEvents();
            times.push_back(Measure::elapsed(timer));
        }
        Measure::write(QStringLiteral("pageSwitch"), QStringLiteral("tagged-%1-all-parts").arg(pages), Measure::getMedian(times));
    }
}

void AppToolContentPerformanceTest::measureDrag()
{
    // Measurement only: one step of a drag (a move of the mouse and the paint of the viewport) of everything and of one
    // object, document (a) at 0.5x, 1x, 2x of COMPLEX_PAGE_OBJECTS, with the complex page as the counts say and forced
    // off (the items move); and of 250 / 500 / 1 000 selected objects (GESTURE_ITEM_LIMIT)
    if (ContentPerformanceMeasure::getFileName().isEmpty())
    {
        return;
    }

    using Documents = ContentPerformanceDocuments;
    using Measure = ContentPerformanceMeasure;
    // The press is on the first path (the rectangle 4 4 3 3 of (a), the start 0 10 of the first stroke of (b))
    QPointF pressPoint(5.5, 5.5);
    const auto measureSteps = [&pressPoint](ContentPerformanceFixture& fixture, size_t selected, std::optional<bool> isComplex) -> double
    {
        pdf::PDFAppEditContentScene* scene = fixture.scene();
        const std::vector<NodeReference> paths = fixture.nodes(Kind::Path);
        fixture.context->getSelection()->setNodes(std::vector<NodeReference>(paths.begin(), paths.begin() + qMin(selected, paths.size())));
        scene->setComplexPageForced(isComplex);
        QCoreApplication::processEvents();
        const QPoint from = fixture.view()->mapFromScene(pressPoint);
        Measure::sendMouse(fixture, QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton);
        Measure::sendMouse(fixture, QEvent::MouseMove, from + QPoint(10, 0), Qt::NoButton, Qt::LeftButton);
        Measure::paint(fixture);
        std::vector<double> times;
        for (int step = 1; step <= Measure::RUNS; ++step)
        {
            QElapsedTimer timer;
            timer.start();
            Measure::sendMouse(fixture, QEvent::MouseMove, from + QPoint(10 + step * 3, step * 2), Qt::NoButton, Qt::LeftButton);
            Measure::settle();
            times.push_back(Measure::elapsed(timer));
        }
        Measure::sendMouse(fixture, QEvent::MouseButtonRelease, from + QPoint(30, 10), Qt::LeftButton, Qt::NoButton);
        QCoreApplication::processEvents();
        const std::optional<pdf::PDFInteger> undone = fixture.session()->undo();
        Q_UNUSED(undone);
        QCoreApplication::processEvents();
        scene->setComplexPageForced(std::nullopt);
        return Measure::getMedian(times);
    };

    for (const int count : { 10000, 20000, 40000 })
    {
        ContentPerformanceFixture fixture(Documents::createRectangles(count));
        QVERIFY(fixture.isExposed);
        QVERIFY(fixture.showPage(0));
        const QString name = QStringLiteral("rectangles-%1").arg(count);
        Measure::write(QStringLiteral("dragStepAll"), name, measureSteps(fixture, size_t(count), std::nullopt));
        Measure::write(QStringLiteral("dragStepAllComplexOff"), name, measureSteps(fixture, size_t(count), false));
        Measure::write(QStringLiteral("dragStepOne"), name, measureSteps(fixture, 1, std::nullopt));
        Measure::write(QStringLiteral("dragStepOneComplexOn"), name, measureSteps(fixture, 1, true));
        for (const size_t selected : { size_t(250), size_t(500), size_t(1000) })
        {
            Measure::write(QStringLiteral("dragStep%1").arg(selected), name, measureSteps(fixture, selected, false));
        }
    }
    pressPoint = QPointF(0.0, 10.0);
    for (const int segments : { 250000, 500000, 1000000 })
    {
        ContentPerformanceFixture fixture(Documents::createPaths(segments));
        QVERIFY(fixture.isExposed);
        QVERIFY(fixture.showPage(0));
        const QString name = QStringLiteral("segments-%1").arg(segments);
        Measure::write(QStringLiteral("dragStepOne"), name, measureSteps(fixture, 1, std::nullopt));
        Measure::write(QStringLiteral("dragStepOneComplexOff"), name, measureSteps(fixture, 1, false));
    }
}

void AppToolContentPerformanceTest::measureType()
{
    // Measurement only: one typed character (the key, its command, the repaint) in one text of document (c)
    if (ContentPerformanceMeasure::getFileName().isEmpty())
    {
        return;
    }

    using Documents = ContentPerformanceDocuments;
    using Measure = ContentPerformanceMeasure;
    for (const int lines : { 2500, 5000, 10000 })
    {
        ContentPerformanceFixture fixture(Documents::createTexts(lines), ContentPerformanceFixture::Parts::Typing);
        QVERIFY(fixture.isExposed);
        QVERIFY(fixture.showPage(0));
        const std::vector<NodeReference> texts = fixture.nodes(Kind::TextObject);
        fixture.context->getSelection()->setNode(texts[3]);
        QVERIFY(fixture.context->getToolController()->activateEditorTool(texts[3]));
        Measure::paint(fixture);
        std::vector<double> times;
        for (int run = 0; run < Measure::RUNS; ++run)
        {
            QElapsedTimer timer;
            timer.start();
            QTest::keyClicks(fixture.view(), QStringLiteral("A"));
            Measure::settle();
            times.push_back(Measure::elapsed(timer));
        }
        Measure::write(QStringLiteral("typeCharacter"), QStringLiteral("texts-%1").arg(lines), Measure::getMedian(times));
    }
}

void AppToolContentPerformanceTest::measureRubberBand()
{
    // Measurement only: a rubber band of Select over the whole page of document (a) - from the press to the selection of
    // all objects and the paint
    if (ContentPerformanceMeasure::getFileName().isEmpty())
    {
        return;
    }

    using Documents = ContentPerformanceDocuments;
    using Measure = ContentPerformanceMeasure;
    for (const int count : { 10000, 20000, 40000 })
    {
        ContentPerformanceFixture fixture(Documents::createRectangles(count));
        QVERIFY(fixture.isExposed);
        QVERIFY(fixture.showPage(0));
        const qreal size = (Documents::getColumns(count) + 2) * Documents::PITCH;
        std::vector<double> times;
        for (int run = 0; run < Measure::RUNS; ++run)
        {
            fixture.context->getSelection()->clear();
            fixture.view()->setZoom(fixture.view()->viewport()->width() / (size + 20.0) * 72.0 / fixture.view()->logicalDpiX());
            fixture.view()->centerOn(QPointF(size / 2.0, size / 2.0));
            QCoreApplication::processEvents();
            // From the gray area outside of the paper (no object under the press: a rubber band, not a drag)
            const QPoint from = fixture.view()->mapFromScene(QPointF(-8.0, -8.0));
            const QPoint to = fixture.view()->mapFromScene(QPointF(size + 8.0, size + 8.0));
            QElapsedTimer timer;
            timer.start();
            Measure::sendMouse(fixture, QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton);
            for (int step = 1; step <= 4; ++step)
            {
                Measure::sendMouse(fixture, QEvent::MouseMove, from + (to - from) * step / 4, Qt::NoButton, Qt::LeftButton);
            }
            Measure::sendMouse(fixture, QEvent::MouseButtonRelease, to, Qt::LeftButton, Qt::NoButton);
            Measure::settle();
            times.push_back(Measure::elapsed(timer));
            QVERIFY2(fixture.context->getSelection()->getNodes().size() == size_t(count), qPrintable(QString::number(fixture.context->getSelection()->getNodes().size())));
        }
        Measure::write(QStringLiteral("rubberBandAll"), QStringLiteral("rectangles-%1").arg(count), Measure::getMedian(times));
    }
}

void AppToolContentPerformanceTest::measureUndo()
{
    // Measurement only: Undo of a move of one object and of a move of everything, document (a)
    if (ContentPerformanceMeasure::getFileName().isEmpty())
    {
        return;
    }

    using Documents = ContentPerformanceDocuments;
    using Measure = ContentPerformanceMeasure;
    for (const int count : { 10000, 20000, 40000 })
    {
        ContentPerformanceFixture fixture(Documents::createRectangles(count));
        QVERIFY(fixture.isExposed);
        QVERIFY(fixture.showPage(0));
        const std::vector<NodeReference> paths = fixture.nodes(Kind::Path);
        const QString name = QStringLiteral("rectangles-%1").arg(count);
        for (const bool isAll : { false, true })
        {
            std::vector<double> commandTimes;
            std::vector<double> undoTimes;
            const std::vector<NodeReference> moved = isAll ? paths : std::vector<NodeReference>{ paths[5] };
            for (int run = 0; run < Measure::RUNS; ++run)
            {
                QElapsedTimer timer;
                timer.start();
                QVERIFY(fixture.context->execute(pdf::PDFContentCommandFactory::createTransform(moved, QTransform::fromTranslate(1, 0))));
                Measure::settle();
                commandTimes.push_back(Measure::elapsed(timer));
                timer.restart();
                QVERIFY(fixture.session()->undo().has_value());
                Measure::settle();
                undoTimes.push_back(Measure::elapsed(timer));
            }
            Measure::write(isAll ? QStringLiteral("moveAll") : QStringLiteral("moveOne"), name, Measure::getMedian(commandTimes));
            Measure::write(isAll ? QStringLiteral("undoMoveAll") : QStringLiteral("undoMoveOne"), name, Measure::getMedian(undoTimes));
        }
    }
}

void AppToolContentPerformanceTest::measurePatternCell()
{
    // Measurement only: a command on one object inside of the cell of /P0 (R20-12), document (e) with 2 000 objects in
    // the cell and 10 000 / 20 000 / 40 000 rectangles filled with /P1 or plain on the page - with the partial rebuild of
    // the backdrop
    if (ContentPerformanceMeasure::getFileName().isEmpty())
    {
        return;
    }

    using Documents = ContentPerformanceDocuments;
    using Measure = ContentPerformanceMeasure;
    for (const int others : { 5000, 10000, 20000 })
    {
        ContentPerformanceFixture fixture(Documents::createPatterns(2000, others), ContentPerformanceFixture::Parts::Isolation);
        QVERIFY(fixture.isExposed);
        QVERIFY(fixture.showPage(0));
        const std::vector<NodeReference> pagePaths = fixture.nodes(Kind::Path);
        QVERIFY(fixture.enterCell(pagePaths.front()));
        const std::vector<NodeReference> cellPaths = fixture.nodes(Kind::Path);
        std::vector<double> times;
        for (int run = 0; run < Measure::RUNS; ++run)
        {
            QElapsedTimer timer;
            timer.start();
            QVERIFY(fixture.context->execute(pdf::PDFContentCommandFactory::createTransform({ cellPaths[run] }, QTransform::fromTranslate(0.5, 0))));
            Measure::settle();
            times.push_back(Measure::elapsed(timer));
        }
        Measure::write(QStringLiteral("cellCommand"), QStringLiteral("patterns-2000-cell-%1x2-page").arg(others), Measure::getMedian(times));
    }
}

QTEST_MAIN(AppToolContentPerformanceTest)

#include "tst_apptoolcontentperformancetest.moc"
