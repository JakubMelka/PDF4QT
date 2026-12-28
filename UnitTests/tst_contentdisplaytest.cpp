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

// Edit Content, stage E1, package P10: the display queries of the core (pdfcontentdisplay.h).
//
// The expected values are computed by hand from the content streams of the tests, the test
// documents (contenttestdocuments.h) and ISO 32000-2; the computation is written in the comments.

#include "contenttestdocuments.h"
#include "pdfcatalog.h"
#include "pdfcms.h"
#include "pdfcolorspaces.h"
#include "pdfcontentcommands.h"
#include "pdfcontentdisplay.h"
#include "pdfcontentdocumentwriter.h"
#include "pdfcontenteditsession.h"
#include "pdfcontentfragment.h"
#include "pdfcontentnode.h"
#include "pdfcontentstate.h"
#include "pdfcontenttreebuilder.h"
#include "pdfdocument.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentreader.h"
#include "pdffont.h"
#include "pdfobject.h"
#include "pdfoperationcontrol.h"
#include "pdfoptionalcontent.h"

#include <QtTest>
#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>
#include <QRectF>
#include <QTransform>

#include <QElapsedTimer>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <thread>
#include <vector>

using namespace pdf;

using Documents = pdftest::ContentTestDocuments;

class ContentDisplayTest : public QObject
{
    Q_OBJECT

private slots:
    // item 1
    void displayStateOfBuilder();
    void displayStateOfExtGState();
    void displayStateOfOverride();
    void displayStateOfAncestorWrap();
    void displayStateOfPatterns();
    void containerMatrixOfForms();
    void containerMatrixCycleAndDepth();
    void containerMatrixOfPatternCell();

    // item 2
    void boundingBoxOfPaths();
    void boundingBoxOfLeaves();
    void boundingBoxOfGroupsAndUnknown();
    void boundingBoxOfShading();
    void boundingBoxThroughUses();

    // item 3
    void textGlyphs();
    void textLines();
    void textLineTolerance();
    void textLineDirection();
    void textVertical();
    void textFlags();
    void textOverride();
    void textThreads();

    // item 4
    void imageOfXObject();
    void imageDecodeAndMasks();
    void imageInlineAndForm();
    void imageLimits();
    void imageRefused();

    // item 5
    void clipChain();
    void clipChainMarkedContentAndText();
    void clippedNodes();

    // item 6
    void counts();

    // item 7
    void shadingGradients();
    void tilingCell();

    // ---- stage E1, fix package FX1 ----
    void meshShadings();
    void meshLimitAndCancel();
    void countsOfComplexPagePolicy();
    void imageCodestreamHeaders();
    void imageResourcesInheritedFromCaller();
    void patternOfMovedObject();
    void tilingCellOfSession();
    void nestedCellOfSession();
    void nestedCellCycleAndSharedNode();
    void nestedCellDepthBound();
    void cellOutsideOfThePage();
    void boundingBoxOfMiterAndUnpaintedPath();
    void boundingBoxOfLongStrokedPath();
    void clippedNodesOfTextInMarkedContent();
    void textVerticalCell();
    void textOfStandardFontByAfm();

    // ---- stage E2, fix package FX11: the glyphs of the Type 3 fonts of the document ----
    void type3GlyphOfRectangle();
    void type3GlyphOfFallbackFontForm();
    void type3GlyphOfStroke();
    void type3GlyphOfImageMask();
    void type3GlyphOfFormAndClip();
    void type3GlyphOfFontMatrixAndNegativeSize();
    void type3ColoredGlyphKeepsCell();
    void type3ShapeGlyphIgnoresColor();
    void type3HostileProcedures_data();
    void type3HostileProcedures();
    void type3QueryBudgetAndCache();
    void type3FontWithoutResources();
    void type3Threads();

    // FX12a
    void imageOfAPastedCopy();

    // CLF (FX12 A.7, form half): a pasted form use is drawn before Apply Changes
    void formOfAPastedCopy();
    void formInsideOfAPastedForm();
    void pastedFormNamingItself();
    void pastedFormUndoAndRedo();

    // CLF2 (review RC3): the container of a pasted form built by a worker, its bounds
    void pastedFormWithALargeImage();
    void pastedFormsSharedByTwoPaths();
    void pastedFormsNamingEachOther();
    void pastedFormsNestedTooDeep();
    void pastedFormRequestedFromTheEventLoop();
    void twoPastesBeforeTheEventLoop();
    void droppedPasteForgetsItsForm();
    void danglingReferenceOfAPastedForm();
    void commandInAPastedFormIsRefused();

private:
    /// The nested cell (FX38): a document of the objects 1, 2, ... (1 the catalog, 2 the pages, 3 the page with
    /// \p pageResources, 4 its content \p pageContent, then \p objects from 5), read from its bytes
    static PDFDocument createRawDocument(const QByteArray& pageContent, const QByteArray& pageResources, const QList<QByteArray>& objects);

    /// A colored tiling pattern stream (ISO 32000-2, 8.7.3.1): /BBox [0 0 20 20], the steps 20, \p resources, \p content
    static QByteArray patternObject(const QByteArray& resources, const QByteArray& content);

    /// The changed cells of \p session (the cells the scene gives a job: only a changed container, written once)
    static PDFContentDisplaySessionCellsPointer changedCells(const PDFDocument* document, const PDFContentEditSession& session);

    /// The fragment of the FormUse nodes of the page of \p document (copied by a session of its own)
    static std::optional<PDFContentFragment> copyFormUses(const PDFDocument& document, QString* errorText);

    /// The container of \p key, when the session has it within 30 s (scaled by PDF4QT_TEST_TIMEOUT_FACTOR) - the event
    /// loop runs meanwhile; nullptr otherwise
    static PDFContentContainerPointer waitForContainer(const PDFContentEditSession* session, const PDFContentContainerKey& key);

    /// The FormUse nodes of a container, in the order of the tree
    static std::vector<PDFContentNodePointer> formUses(const PDFContentContainerPointer& container);

    /// A session of a new document (one page "0 0 5 5 re f" without resources), into which \p fragment is pasted in
    /// place on the page; nullptr with \p errorText, when the paste fails
    static std::unique_ptr<PDFContentEditSession> pasteIntoNewDocument(const PDFContentFragment& fragment, QString* errorText);

    static PDFContentContainerKey pageKey(const PDFDocument& document);
    static PDFContentContainerPointer build(const PDFDocument& document, const PDFContentContainerKey& key);

    /// The same with the resources of the content, which draws a form without /Resources of its
    /// own (PDFContentBuildContext::callerResources)
    static PDFContentContainerPointer build(const PDFDocument& document, const PDFContentContainerKey& key, const PDFObject& callerResources);

    /// The document of the mesh shadings (createMeshDocument in the source file): /S1 function based,
    /// /S4 free-form, /S5 lattice-form, /S6 Coons, /S7 tensor-product, and the large /L4, /L4E,
    /// /L5, /L6 for the limit
    static PDFDocument createMeshDocument(const QByteArray& content);

    /// A baseline JPEG of one 8 x 8 gray block of the sample \p sample (ISO/IEC 10918-1 Annex B;
    /// the tables of tst_imageoptimizertest.cpp: the quantization 8, so the sample is coded as its
    /// DC coefficient sample - 128); \p withEndMarker: EOI at the end; \p width, \p height: the size
    /// written into SOF (one block is coded whatever it says)
    static QByteArray createGrayJpeg(int sample, int width, int height, bool withEndMarker);

    /// A JPEG 2000 codestream of SOC and SIZ only (ISO/IEC 15444-1, A.5.1): one component of 8 bits
    static QByteArray createJpeg2000Codestream(quint32 width, quint32 height);

    /// The color of a pixel within \p tolerance of the expected one, opaque
    static bool isPixelNear(const QImage& image, int x, int y, int red, int green, int blue, int tolerance);

    /// The bytes of the values (each one modulo 256)
    static QByteArray bytes(std::initializer_list<int> values);

    /// An operation control, which is canceled from its \p cancelAt-th question on; it counts them
    class CountingControl : public PDFOperationControl
    {
    public:
        explicit CountingControl(int cancelAt) : m_cancelAt(cancelAt) { }
        virtual bool isOperationCanceled() const override { return ++m_count >= m_cancelAt; }
        int getCount() const { return m_count; }

    private:
        int m_cancelAt = 0;
        mutable std::atomic<int> m_count = 0;
    };

    /// A copy of the container with an override of a node
    static PDFContentContainerPointer withOverride(const PDFContentContainerPointer& container, PDFContentNodeId id, const PDFContentStateOverride& override);

    static PDFContentStateValue makeReal(PDFReal value);
    static PDFContentStateValue makeInteger(PDFInteger value);
    static PDFContentStateValue makeColor(QByteArray deviceSpace, std::vector<PDFReal> components);

    static bool isClose(PDFReal left, PDFReal right) { return std::abs(left - right) <= 1e-9; }
    static bool isClose(const QTransform& left, const QTransform& right);
    static bool isClose(const QRectF& left, const QRectF& right, PDFReal tolerance);
    static bool isClose(const QPointF& left, const QPointF& right) { return isClose(left.x(), right.x()) && isClose(left.y(), right.y()); }
    static bool isRgb(const QColor& color, int red, int green, int blue);

    static PDFContentDisplayContext createContext(const PDFDocument* document);

    /// The document of the shadings: /Sh1 axial without /BBox, /Sh2 axial with /BBox [0 0 50 50] (both
    /// /Coords [0 0 100 0], DeviceRGB, the function of the type 2 from red to blue, N 1), /Sh3 radial,
    /// /Sh4 function based (type 1); the shading pattern /PS
    static PDFDocument createShadingDocument(const QByteArray& content);

    /// A hand-made form container of the key Form(reference) with /Matrix \p matrix and a FormUse
    /// (identifier 2, the identity as its state) of the form \p usedForm (none, when not valid)
    static PDFContentContainerPointer createHandMadeForm(PDFObjectReference reference, const QTransform& matrix, PDFObjectReference usedForm);

    /// A page with \p content and the image XObjects of \p images: /Im0, /Im1, ... - each the
    /// entries of the dictionary (/Type /XObject /Subtype /Image added) and the data
    using ImageDefinition = std::pair<Documents::DictionaryEntries, QByteArray>;
    static PDFDocument createImageDocument(const QByteArray& content, std::vector<ImageDefinition> images);

    /// Decodes the first image of the page
    static PDFContentDisplayImage decodeFirstImage(const PDFDocument& document, const PDFContentDisplayImageOptions& options, const PDFOperationControl* control);

    /// The color of a pixel (not premultiplied) as "r g b a"
    static QByteArray getPixel(const QImage& image, int x, int y);

    /// An operation control, which is canceled
    class CanceledControl : public PDFOperationControl
    {
    public:
        virtual bool isOperationCanceled() const override { return true; }
    };

    // ---- FX11 ----

    /// Adds the rest of a Type 3 font of createType3GlyphDocument: entries of its dictionary (its
    /// /Resources), changes of its /CharProcs and the categories of the resources of the page
    using Type3Adjust = std::function<void(PDFDocumentBuilder* builder, const PDFObject& font, Documents::DictionaryEntries& fontEntries,
                                           Documents::DictionaryEntries& charProcs, Documents::DictionaryEntries& pageResources)>;

    /// A page with \p content and the Type 3 font /T written by hand: /FontMatrix \p fontMatrix,
    /// /FontBBox [0 0 1000 1000], /FirstChar 0, /LastChar 255, /Widths 1000 for every code, /Encoding
    /// << /Differences [c /gc ...] >> and /CharProcs << /gc (a stream of the procedure) >> for each code
    /// c of \p procedures; \p adjust adds the rest (nullptr: /Resources << >>, as the fallback fonts)
    static PDFDocument createType3GlyphDocument(const QByteArray& content, const std::vector<std::pair<int, QByteArray>>& procedures,
                                                const std::vector<PDFReal>& fontMatrix, const Type3Adjust& adjust);

    /// The text for drawing of the first text object of the page (the context of the document)
    static PDFContentDisplayTextPointer getFirstText(const PDFDocument& document);

    /// A form XObject with /BBox [0 0 1000 1000], /Matrix \p matrix (none, when empty), \p content and
    /// /Resources \p resources (none, when null) at \p reference (an invalid one: a new object)
    static PDFObject addForm(PDFDocumentBuilder* builder, PDFObjectReference reference, const QByteArray& content,
                             const std::vector<PDFReal>& matrix, const PDFObject& resources);

    /// The box of the outline of a glyph in the glyph space of the display; a null rectangle without an outline
    static QRectF getOutlineBox(const PDFContentDisplayGlyph& glyph);

    /// PDF4QT_TEST_TIMEOUT_FACTOR, at least 1
    static int getTimeoutFactor();
};

PDFContentContainerKey ContentDisplayTest::pageKey(const PDFDocument& document)
{
    return PDFContentContainerKey::createPage(0, document.getCatalog()->getPage(0)->getPageReference());
}

PDFContentContainerPointer ContentDisplayTest::build(const PDFDocument& document, const PDFContentContainerKey& key)
{
    return build(document, key, PDFObject());
}

PDFContentContainerPointer ContentDisplayTest::build(const PDFDocument& document, const PDFContentContainerKey& key, const PDFObject& callerResources)
{
    // The caches live only for the call: the container must not need them afterwards
    PDFCMSGeneric cms;
    PDFFontCache fontCache(32, 32);
    PDFICCProfileCache iccProfileCache;
    PDFOptionalContentActivity activity(&document, OCUsage::View, nullptr);
    fontCache.setDocument(PDFModifiedDocument(const_cast<PDFDocument*>(&document), &activity));
    iccProfileCache.setDocument(PDFModifiedDocument(const_cast<PDFDocument*>(&document), &activity));

    PDFContentBuildContext context;
    context.fontCache = &fontCache;
    context.iccProfileCache = &iccProfileCache;
    context.cms = &cms;
    context.pageIndex = 0;
    context.callerResources = callerResources;

    return PDFContentTreeBuilder::build(&document, key, nullptr, context, PDFContentBuildOptions(), nullptr, nullptr).container;
}

PDFContentContainerPointer ContentDisplayTest::withOverride(const PDFContentContainerPointer& container, PDFContentNodeId id, const PDFContentStateOverride& override)
{
    PDFContentContainerEditor editor(container);
    PDFContentNode::Data data = *editor.getNodeData(id);
    data.override = override;
    editor.setNodeData(id, data);
    return editor.build();
}

PDFContentStateValue ContentDisplayTest::makeReal(PDFReal value)
{
    PDFContentStateValue result;
    result.kind = PDFContentStateValue::Kind::Real;
    result.real = value;
    return result;
}

PDFContentStateValue ContentDisplayTest::makeInteger(PDFInteger value)
{
    PDFContentStateValue result;
    result.kind = PDFContentStateValue::Kind::Integer;
    result.integer = value;
    return result;
}

PDFContentStateValue ContentDisplayTest::makeColor(QByteArray deviceSpace, std::vector<PDFReal> components)
{
    PDFContentStateValue result;
    result.kind = PDFContentStateValue::Kind::Color;
    result.color.deviceSpace = std::move(deviceSpace);
    result.color.components = std::move(components);
    return result;
}

bool ContentDisplayTest::isClose(const QTransform& left, const QTransform& right)
{
    return isClose(left.m11(), right.m11()) && isClose(left.m12(), right.m12()) && isClose(left.m21(), right.m21()) &&
           isClose(left.m22(), right.m22()) && isClose(left.dx(), right.dx()) && isClose(left.dy(), right.dy());
}

bool ContentDisplayTest::isClose(const QRectF& left, const QRectF& right, PDFReal tolerance)
{
    const bool result = std::abs(left.left() - right.left()) <= tolerance && std::abs(left.top() - right.top()) <= tolerance &&
                        std::abs(left.width() - right.width()) <= tolerance && std::abs(left.height() - right.height()) <= tolerance;
    if (!result)
    {
        qWarning() << "rectangle" << left << "expected" << right;
    }
    return result;
}

bool ContentDisplayTest::isRgb(const QColor& color, int red, int green, int blue)
{
    // 8-bit channels of an opaque RGB color, one step of rounding allowed (0.5 -> 127 or 128)
    const bool result = color.isValid() && color.spec() == QColor::Rgb && std::abs(color.red() - red) <= 1 &&
                        std::abs(color.green() - green) <= 1 && std::abs(color.blue() - blue) <= 1 && color.alpha() == 255;
    if (!result)
    {
        qWarning() << "color" << color << "expected" << red << green << blue;
    }
    return result;
}

PDFContentDisplayContext ContentDisplayTest::createContext(const PDFDocument* document)
{
    PDFContentDisplayContext context;
    context.document = document;
    return context;
}

PDFDocument ContentDisplayTest::createShadingDocument(const QByteArray& content)
{
    return Documents::createDocument(content, [](PDFDocumentBuilder* builder)
    {
        Q_UNUSED(builder);
        auto createShading = [](bool hasBox)
        {
            PDFObject function = Documents::createDictionaryObject({ { "FunctionType", PDFObject::createInteger(2) },
                                                                     { "Domain", Documents::createIntegerArrayObject({ 0, 1 }) },
                                                                     { "C0", Documents::createIntegerArrayObject({ 1, 0, 0 }) },
                                                                     { "C1", Documents::createIntegerArrayObject({ 0, 0, 1 }) },
                                                                     { "N", PDFObject::createInteger(1) } });
            Documents::DictionaryEntries entries = { { "ShadingType", PDFObject::createInteger(2) },
                                                     { "ColorSpace", PDFObject::createName("DeviceRGB") },
                                                     { "Coords", Documents::createIntegerArrayObject({ 0, 0, 100, 0 }) },
                                                     { "Function", std::move(function) } };
            if (hasBox)
            {
                entries.emplace_back("BBox", Documents::createIntegerArrayObject({ 0, 0, 50, 50 }));
            }
            return Documents::createDictionaryObject(std::move(entries));
        };

        // /Sh3: radial, the circles (10 10) r 0 and (10 10) r 50, /Extend [true false]
        PDFObject radial = Documents::createDictionaryObject({ { "ShadingType", PDFObject::createInteger(3) },
                                                               { "ColorSpace", PDFObject::createName("DeviceGray") },
                                                               { "Coords", Documents::createIntegerArrayObject({ 10, 10, 0, 10, 10, 50 }) },
                                                               { "Extend", Documents::createArrayObject({ PDFObject::createBool(true), PDFObject::createBool(false) }) },
                                                               { "Function", Documents::createDictionaryObject({ { "FunctionType", PDFObject::createInteger(2) },
                                                                                                                 { "Domain", Documents::createIntegerArrayObject({ 0, 1 }) },
                                                                                                                 { "C0", Documents::createIntegerArrayObject({ 0 }) },
                                                                                                                 { "C1", Documents::createIntegerArrayObject({ 1 }) },
                                                                                                                 { "N", PDFObject::createInteger(1) } }) } });

        // /Sh4: function based (type 1), the PostScript function { pop } of two variables
        PDFObject function = Documents::addStreamObject(builder, { { "FunctionType", PDFObject::createInteger(4) },
                                                                   { "Domain", Documents::createIntegerArrayObject({ 0, 1, 0, 1 }) },
                                                                   { "Range", Documents::createIntegerArrayObject({ 0, 1 }) } }, QByteArray("{ pop }"));
        PDFObject functionShading = Documents::createDictionaryObject({ { "ShadingType", PDFObject::createInteger(1) },
                                                                        { "ColorSpace", PDFObject::createName("DeviceGray") },
                                                                        { "Function", function } });

        // /PS: a shading pattern of the axial shading with /Matrix [1 0 0 1 5 5]
        PDFObject pattern = Documents::createDictionaryObject({ { "PatternType", PDFObject::createInteger(2) },
                                                                { "Shading", createShading(false) },
                                                                { "Matrix", Documents::createIntegerArrayObject({ 1, 0, 0, 1, 5, 5 }) } });

        PDFDictionaryBuilder resources;
        resources.addEntry(PDFInplaceOrMemoryString("Shading"), Documents::createDictionaryObject({ { "Sh1", createShading(false) }, { "Sh2", createShading(true) },
                                                                                                    { "Sh3", radial }, { "Sh4", functionShading } }));
        resources.addEntry(PDFInplaceOrMemoryString("Pattern"), Documents::createDictionaryObject({ { "PS", pattern } }));
        return resources;
    });
}

PDFContentContainerPointer ContentDisplayTest::createHandMadeForm(PDFObjectReference reference, const QTransform& matrix, PDFObjectReference usedForm)
{
    PDFContentContainerEditor editor(PDFContentContainerKey::createForm(reference));
    editor.getContainerData().matrix = matrix;
    if (usedForm.isValid())
    {
        PDFContentNode::Data data;
        data.kind = PDFContentNodeKind::FormUse;
        data.id = PDFContentNodeId{ 2 };
        data.state = std::make_shared<const PDFContentResolvedState>();
        data.symbolicState = std::make_shared<const PDFContentSymbolicState>();
        data.xobject = usedForm;
        editor.insertNode(std::move(data), PDFContentNodeId{ 1 }, -1);
    }
    return editor.build();
}

PDFDocument ContentDisplayTest::createImageDocument(const QByteArray& content, std::vector<ImageDefinition> images)
{
    return Documents::createDocument(content, [&images](PDFDocumentBuilder* builder)
    {
        Documents::DictionaryEntries xobjects;
        for (size_t i = 0; i < images.size(); ++i)
        {
            Documents::DictionaryEntries entries = { { "Type", PDFObject::createName("XObject") }, { "Subtype", PDFObject::createName("Image") } };
            for (auto& entry : images[i].first)
            {
                entries.push_back(std::move(entry));
            }
            xobjects.emplace_back("Im" + QByteArray::number(qulonglong(i)), Documents::addStreamObject(builder, std::move(entries), images[i].second));
        }

        PDFDictionaryBuilder resources;
        resources.addEntry(PDFInplaceOrMemoryString("XObject"), Documents::createDictionaryObject(std::move(xobjects)));
        return resources;
    });
}

PDFContentDisplayImage ContentDisplayTest::decodeFirstImage(const PDFDocument& document, const PDFContentDisplayImageOptions& options, const PDFOperationControl* control)
{
    PDFContentContainerPointer container = build(document, pageKey(document));
    const std::vector<PDFContentNodePointer> images = Documents::findNodes(*container, PDFContentNodeKind::Image);
    if (images.empty())
    {
        return PDFContentDisplayImage();
    }
    return PDFContentDisplay::decodeImage(&document, container, images[0]->getId(), options, control);
}

PDFDocument ContentDisplayTest::createRawDocument(const QByteArray& pageContent, const QByteArray& pageResources, const QList<QByteArray>& objects)
{
    QList<QByteArray> all;
    all << QByteArray("<< /Type /Catalog /Pages 2 0 R >>");
    all << QByteArray("<< /Type /Pages /Kids [3 0 R] /Count 1 >>");
    all << QByteArray("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 200 200] /Resources ") + pageResources + " /Contents 4 0 R >>";
    all << QByteArray("<< /Length ") + QByteArray::number(pageContent.size()) + " >>\nstream\n" + pageContent + "\nendstream";
    all << objects;

    QByteArray data("%PDF-1.7\n");
    std::vector<qsizetype> offsets;
    for (qsizetype i = 0; i < all.size(); ++i)
    {
        offsets.push_back(data.size());
        data += QByteArray::number(i + 1) + " 0 obj\n" + all[i] + "\nendobj\n";
    }
    const qsizetype xref = data.size();
    data += "xref\n0 " + QByteArray::number(all.size() + 1) + "\n0000000000 65535 f \n";
    for (const qsizetype offset : offsets)
    {
        data += QByteArray::number(offset).rightJustified(10, '0') + " 00000 n \n";
    }
    data += "trailer\n<< /Size " + QByteArray::number(all.size() + 1) + " /Root 1 0 R >>\nstartxref\n" + QByteArray::number(xref) + "\n%%EOF\n";

    PDFDocumentReader reader(nullptr, [](bool* ok) { *ok = false; return QString(); }, true, false);
    return reader.readFromBuffer(data);
}

QByteArray ContentDisplayTest::patternObject(const QByteArray& resources, const QByteArray& content)
{
    return QByteArray("<< /PatternType 1 /PaintType 1 /TilingType 1 /BBox [0 0 20 20] /XStep 20 /YStep 20 /Resources ") + resources +
           " /Length " + QByteArray::number(content.size()) + " >>\nstream\n" + content + "\nendstream";
}

PDFContentDisplaySessionCellsPointer ContentDisplayTest::changedCells(const PDFDocument* document, const PDFContentEditSession& session)
{
    std::shared_ptr<PDFContentDisplaySessionCells> cells = std::make_shared<PDFContentDisplaySessionCells>();
    for (const PDFContentContainerKey& key : session.getContainerKeys())
    {
        const PDFContentContainerPointer container = key.kind == PDFContentContainerKey::Kind::PatternCell ? session.getContainer(key) : PDFContentContainerPointer();
        if (container && !container->isUnchanged())
        {
            std::optional<PDFContentDisplaySessionCell> cell = PDFContentDisplay::writeSessionCell(document, *container);
            if (cell)
            {
                (*cells)[key.reference] = std::move(*cell);
            }
        }
    }
    return cells;
}

QByteArray ContentDisplayTest::getPixel(const QImage& image, int x, int y)
{
    const QColor color = image.pixelColor(x, y);
    return QByteArray::number(color.red()) + " " + QByteArray::number(color.green()) + " " + QByteArray::number(color.blue()) + " " + QByteArray::number(color.alpha());
}

// ---------------------------------------------------------------- item 1

void ContentDisplayTest::displayStateOfBuilder()
{
    // The state of the path: 2 w, 1 J (round cap), 2 j (bevel join), 5 M, [3 1] 0 d, the red fill,
    // the blue stroke, the CTM [2 0 0 2 10 20] (ISO 32000-2, 8.4.3)
    PDFDocument document = Documents::createDocument("q 2 w 1 J 2 j 5 M [3 1] 0 d 1 0 0 rg 0 0 1 RG 2 0 0 2 10 20 cm 0 0 10 10 re B Q", &Documents::createNoResources);
    PDFContentContainerPointer container = build(document, pageKey(document));
    QVERIFY(container);

    const std::vector<PDFContentNodePointer> paths = Documents::findNodes(*container, PDFContentNodeKind::Path);
    QCOMPARE(paths.size(), size_t(1));

    const std::optional<PDFContentDisplayState> state = PDFContentDisplay::getDisplayState(*container, paths[0]->getId(), createContext(&document));
    QVERIFY(state);
    QVERIFY(isClose(state->matrix, QTransform(2, 0, 0, 2, 10, 20)));
    QCOMPARE(state->lineWidth, 2.0);
    QCOMPARE(state->lineCap, Qt::RoundCap);
    QCOMPARE(state->lineJoin, Qt::BevelJoin);
    QCOMPARE(state->miterLimit, 5.0);
    QCOMPARE(state->dashPattern.getDashArray(), (std::vector<PDFReal>{ 3, 1 }));
    QCOMPARE(state->dashPattern.getDashOffset(), 0.0);
    QCOMPARE(state->fillColor.kind, PDFContentDisplayColor::Kind::Color);
    QVERIFY(isRgb(state->fillColor.color, 255, 0, 0));
    QVERIFY(!state->fillColor.isOverridden);
    QVERIFY(isRgb(state->strokeColor.color, 0, 0, 255));
    QCOMPARE(state->alphaFilling, 1.0);
    QCOMPARE(state->blendMode, BlendMode::Normal);
    QVERIFY(!state->hasSoftMask);
    QVERIFY(state->overriddenProperties.isEmpty());

    // The group itself has the state before q (the identity, the defaults: black, 1 w)
    const std::optional<PDFContentDisplayState> groupState = PDFContentDisplay::getDisplayState(*container, Documents::findNodes(*container, PDFContentNodeKind::Group)[0]->getId(), createContext(&document));
    QVERIFY(groupState);
    QVERIFY(groupState->matrix.isIdentity());
    QCOMPARE(groupState->lineWidth, 1.0);
    QVERIFY(isRgb(groupState->fillColor.color, 0, 0, 0));

    // An unknown node has no state
    QVERIFY(!PDFContentDisplay::getDisplayState(*container, PDFContentNodeId{ 999 }, createContext(&document)));
}

void ContentDisplayTest::displayStateOfExtGState()
{
    // /G1: /CA 0.5 /ca 0.25 /BM /Multiply (ISO 32000-2, Table 57)
    PDFDocument document = Documents::createDocument("/G1 gs 0 0 10 10 re f", [](PDFDocumentBuilder*)
    {
        PDFDictionaryBuilder resources;
        resources.addEntry(PDFInplaceOrMemoryString("ExtGState"), Documents::createDictionaryObject({ { "G1", Documents::createDictionaryObject({ { "CA", PDFObject::createReal(0.5) },
                                                                                                                                                 { "ca", PDFObject::createReal(0.25) },
                                                                                                                                                 { "BM", PDFObject::createName("Multiply") } }) } }));
        return resources;
    });
    PDFContentContainerPointer container = build(document, pageKey(document));
    const std::optional<PDFContentDisplayState> state = PDFContentDisplay::getDisplayState(*container, Documents::findNodes(*container, PDFContentNodeKind::Path)[0]->getId(), createContext(&document));
    QVERIFY(state);
    QCOMPARE(state->alphaStroking, 0.5);
    QCOMPARE(state->alphaFilling, 0.25);
    QCOMPARE(state->blendMode, BlendMode::Multiply);

    // The soft mask of /GS1 is in effect at the image
    PDFDocument maskDocument = Documents::createSoftMaskImageDocument();
    PDFContentContainerPointer maskContainer = build(maskDocument, pageKey(maskDocument));
    const std::optional<PDFContentDisplayState> maskState = PDFContentDisplay::getDisplayState(*maskContainer, Documents::findNodes(*maskContainer, PDFContentNodeKind::Image)[0]->getId(), createContext(&maskDocument));
    QVERIFY(maskState);
    QVERIFY(maskState->hasSoftMask);

    // 3 Tr: the text show is invisible
    PDFDocument textDocument = Documents::createFontsDocument("BT /F1 10 Tf 3 Tr (A) Tj ET");
    PDFContentContainerPointer textContainer = build(textDocument, pageKey(textDocument));
    const std::optional<PDFContentDisplayState> textState = PDFContentDisplay::getDisplayState(*textContainer, Documents::findNodes(*textContainer, PDFContentNodeKind::TextShow)[0]->getId(), createContext(&textDocument));
    QVERIFY(textState);
    QCOMPARE(textState->textRenderingMode, TextRenderingMode::Invisible);
}

void ContentDisplayTest::displayStateOfOverride()
{
    PDFDocument document = Documents::createDocument("q 2 0 0 2 10 20 cm 0 0 10 10 re B Q", &Documents::createNoResources);
    PDFContentContainerPointer container = build(document, pageKey(document));
    const PDFContentNodeId pathId = Documents::findNodes(*container, PDFContentNodeKind::Path)[0]->getId();

    PDFContentStateOverride override;
    override.transform = QTransform(1, 0, 0, 1, 5, 7);
    override.properties[PDFContentStateProperty::LineWidth] = makeReal(4);
    override.properties[PDFContentStateProperty::LineCap] = makeInteger(2);
    override.properties[PDFContentStateProperty::LineJoin] = makeInteger(1);
    override.properties[PDFContentStateProperty::AlphaFilling] = makeReal(0.5);
    override.properties[PDFContentStateProperty::FillColor] = makeColor("DeviceRGB", { 0, 1, 0 });
    override.properties[PDFContentStateProperty::StrokeColor] = makeColor("DeviceCMYK", { 0, 0, 0, 1 });
    PDFContentStateValue blend;
    blend.kind = PDFContentStateValue::Kind::Name;
    blend.name = "Screen";
    override.properties[PDFContentStateProperty::BlendMode] = blend;

    PDFContentContainerPointer changed = withOverride(container, pathId, override);
    const std::optional<PDFContentDisplayState> state = PDFContentDisplay::getDisplayState(*changed, pathId, createContext(&document));
    QVERIFY(state);

    // T x CTM: a point p goes to (p + (5, 7)) * 2 + (10, 20) = (2x + 20, 2y + 34)
    QVERIFY(isClose(state->matrix, QTransform(2, 0, 0, 2, 20, 34)));
    QCOMPARE(state->lineWidth, 4.0);
    QCOMPARE(state->lineCap, Qt::SquareCap);
    QCOMPARE(state->lineJoin, Qt::RoundJoin);
    QCOMPARE(state->alphaFilling, 0.5);
    QCOMPARE(state->alphaStroking, 1.0);
    QCOMPARE(state->blendMode, BlendMode::Screen);
    QCOMPARE(state->fillColor.kind, PDFContentDisplayColor::Kind::Color);
    QVERIFY(state->fillColor.isOverridden);
    QVERIFY(isRgb(state->fillColor.color, 0, 255, 0));
    QCOMPARE(state->fillColor.value.components, (std::vector<PDFReal>{ 0, 1, 0 }));

    // DeviceCMYK 0 0 0 1 is black (the generic conversion: R = (1 - C)(1 - K) ...)
    QVERIFY(isRgb(state->strokeColor.color, 0, 0, 0));
    QVERIFY(state->overriddenProperties.contains(PDFContentStateProperty::FillColor));
    QVERIFY(state->overriddenProperties.contains(PDFContentStateProperty::LineWidth));
    QVERIFY(!state->overriddenProperties.contains(PDFContentStateProperty::DashPattern));

    // DeviceGray 0.5 is the gray of the half intensity; a blend mode array takes its first known name
    PDFContentStateOverride grayOverride;
    grayOverride.properties[PDFContentStateProperty::FillColor] = makeColor("DeviceGray", { 0.5 });
    PDFContentStateValue blendArray;
    blendArray.kind = PDFContentStateValue::Kind::Object;
    blendArray.object = Documents::createArrayObject({ PDFObject::createName("Unknown"), PDFObject::createName("Darken") });
    grayOverride.properties[PDFContentStateProperty::BlendMode] = blendArray;
    const std::optional<PDFContentDisplayState> grayState = PDFContentDisplay::getDisplayState(*withOverride(container, pathId, grayOverride), pathId, createContext(&document));
    QVERIFY(grayState);
    QVERIFY(isRgb(grayState->fillColor.color, 128, 128, 128));
    QCOMPARE(grayState->blendMode, BlendMode::Darken);
    QVERIFY(isClose(grayState->matrix, QTransform(2, 0, 0, 2, 10, 20)));

    // A wrong number of components: the color is not converted, the value is kept
    PDFContentStateOverride wrongOverride;
    wrongOverride.properties[PDFContentStateProperty::FillColor] = makeColor("DeviceRGB", { 0.5, 0.5 });
    const std::optional<PDFContentDisplayState> wrongState = PDFContentDisplay::getDisplayState(*withOverride(container, pathId, wrongOverride), pathId, createContext(&document));
    QVERIFY(wrongState);
    QCOMPARE(wrongState->fillColor.kind, PDFContentDisplayColor::Kind::Unconverted);
    QCOMPARE(wrongState->fillColor.value.components.size(), size_t(2));

    // A space of the document: [/Indexed /DeviceRGB 1 <FF0000 00FF00>], the index 1 is green
    // (ISO 32000-2, 8.6.6.3); without a document it stays unconverted
    PDFContentStateOverride indexedOverride;
    PDFContentStateValue indexed = makeColor(QByteArray(), { 1 });
    indexed.color.colorSpaceObject = Documents::createArrayObject({ PDFObject::createName("Indexed"), PDFObject::createName("DeviceRGB"), PDFObject::createInteger(1),
                                                                    PDFObject::createString(QByteArray("\xFF\x00\x00\x00\xFF\x00", 6)) });
    indexedOverride.properties[PDFContentStateProperty::FillColor] = indexed;
    PDFContentContainerPointer indexedContainer = withOverride(container, pathId, indexedOverride);
    const std::optional<PDFContentDisplayState> indexedState = PDFContentDisplay::getDisplayState(*indexedContainer, pathId, createContext(&document));
    QVERIFY(indexedState);
    QCOMPARE(indexedState->fillColor.kind, PDFContentDisplayColor::Kind::Color);
    QVERIFY(isRgb(indexedState->fillColor.color, 0, 255, 0));
    const std::optional<PDFContentDisplayState> noDocumentState = PDFContentDisplay::getDisplayState(*indexedContainer, pathId, createContext(nullptr));
    QVERIFY(noDocumentState);
    QCOMPARE(noDocumentState->fillColor.kind, PDFContentDisplayColor::Kind::Unconverted);
    QCOMPARE(noDocumentState->fillColor.value.components, (std::vector<PDFReal>{ 1 }));
}

void ContentDisplayTest::displayStateOfAncestorWrap()
{
    // The wrap of the text object (R-1) reaches its shows: the matrix M = [1 0 0 1 5 0] (the CTM
    // of the shows equals the one at BT, so T = M) and the red fill - except for the show B, whose
    // fill the operator rg inside of the object sets (its symbolic source differs)
    PDFDocument document = Documents::createFontsDocument("BT /F1 10 Tf (A) Tj 0 0 1 rg (B) Tj ET");
    PDFContentContainerPointer container = build(document, pageKey(document));
    const PDFContentNodeId textId = Documents::findNodes(*container, PDFContentNodeKind::TextObject)[0]->getId();

    PDFContentStateOverride override;
    override.transform = QTransform(1, 0, 0, 1, 5, 0);
    override.properties[PDFContentStateProperty::FillColor] = makeColor("DeviceRGB", { 1, 0, 0 });
    PDFContentContainerPointer changed = withOverride(container, textId, override);

    const std::vector<PDFContentNodePointer> shows = Documents::findNodes(*changed, PDFContentNodeKind::TextShow);
    QCOMPARE(shows.size(), size_t(2));
    const std::optional<PDFContentDisplayState> stateA = PDFContentDisplay::getDisplayState(*changed, shows[0]->getId(), createContext(&document));
    const std::optional<PDFContentDisplayState> stateB = PDFContentDisplay::getDisplayState(*changed, shows[1]->getId(), createContext(&document));
    QVERIFY(stateA && stateB);
    QVERIFY(isClose(stateA->matrix, QTransform(1, 0, 0, 1, 5, 0)));
    QVERIFY(isClose(stateB->matrix, QTransform(1, 0, 0, 1, 5, 0)));
    QVERIFY(isRgb(stateA->fillColor.color, 255, 0, 0));
    QVERIFY(stateA->fillColor.isOverridden);
    QVERIFY(isRgb(stateB->fillColor.color, 0, 0, 255));
    QVERIFY(!stateB->fillColor.isOverridden);
}

void ContentDisplayTest::displayStateOfPatterns()
{
    // createTwoTilingPatternsDocument: "/CsP cs 0 0.5 0 /PU scn ... f" (the uncolored /PU in the
    // color 0 0.5 0 of DeviceRGB), "/Pattern cs /PC scn ... f" (the colored /PC), "/CsP CS 1 0 0 /PU
    // SCN ... S" (the stroke /PU in red)
    PDFDocument document = Documents::createTwoTilingPatternsDocument();
    PDFContentContainerPointer container = build(document, pageKey(document));
    const std::vector<PDFContentNodePointer> paths = Documents::findNodes(*container, PDFContentNodeKind::Path);
    QCOMPARE(paths.size(), size_t(3));

    const PDFDictionary* resources = document.getDictionaryFromObject(document.getCatalog()->getPage(0)->getResources());
    const PDFDictionary* patterns = document.getDictionaryFromObject(resources->get("Pattern"));
    const PDFObject uncolored = patterns->get("PU");
    const PDFObject colored = patterns->get("PC");
    QVERIFY(uncolored.isReference() && colored.isReference());

    const std::optional<PDFContentDisplayState> first = PDFContentDisplay::getDisplayState(*container, paths[0]->getId(), createContext(&document));
    QVERIFY(first);
    QCOMPARE(first->fillColor.kind, PDFContentDisplayColor::Kind::Pattern);
    QCOMPARE(first->fillColor.patternObject.getReference(), uncolored.getReference());
    QVERIFY(isRgb(first->fillColor.color, 0, 128, 0));

    const std::optional<PDFContentDisplayState> second = PDFContentDisplay::getDisplayState(*container, paths[1]->getId(), createContext(&document));
    QVERIFY(second);
    QCOMPARE(second->fillColor.kind, PDFContentDisplayColor::Kind::Pattern);
    QCOMPARE(second->fillColor.patternObject.getReference(), colored.getReference());
    QVERIFY(!second->fillColor.color.isValid());

    const std::optional<PDFContentDisplayState> third = PDFContentDisplay::getDisplayState(*container, paths[2]->getId(), createContext(&document));
    QVERIFY(third);
    QCOMPARE(third->strokeColor.kind, PDFContentDisplayColor::Kind::Pattern);
    QVERIFY(isRgb(third->strokeColor.color, 255, 0, 0));
    QCOMPARE(third->lineWidth, 8.0);
}

void ContentDisplayTest::containerMatrixOfForms()
{
    // createFormDocument: /Fm1 (/Matrix [2 0 0 2 10 20]) drawn by "q /Fm1 Do Q" and by "q 1 0 0 1 100 0
    // cm /Fm1 Do Q" - one form shared by two paths of uses -, /Fm2 by "/Fm2 Do"
    PDFDocument document = Documents::createFormDocument();
    PDFContentContainerPointer page = build(document, pageKey(document));
    const std::vector<PDFContentNodePointer> uses = Documents::findNodes(*page, PDFContentNodeKind::FormUse);
    QCOMPARE(uses.size(), size_t(3));

    PDFContentContainerPointer form = build(document, PDFContentContainerKey::createForm(uses[0]->getData().xobject));
    QVERIFY(form);

    // An empty path: the default space of the container itself
    QVERIFY(PDFContentDisplay::getContainerMatrix(*form, { })->isIdentity());

    const std::optional<QTransform> first = PDFContentDisplay::getContainerMatrix(*form, { PDFContentDisplayUse{ page, uses[0]->getId() } });
    const std::optional<QTransform> second = PDFContentDisplay::getContainerMatrix(*form, { PDFContentDisplayUse{ page, uses[1]->getId() } });
    QVERIFY(first && second);
    QVERIFY(isClose(*first, QTransform(2, 0, 0, 2, 10, 20)));
    QVERIFY(isClose(*second, QTransform(2, 0, 0, 2, 110, 20)));

    // The rectangle of the form [5 5 25 15] is at x 120 ... 160, y 30 ... 50 through the second use
    const PDFContentNodeId rectangleId = Documents::findNodes(*form, PDFContentNodeKind::Path)[0]->getId();
    const std::optional<PDFContentDisplayState> state = PDFContentDisplay::getDisplayState(*form, rectangleId, createContext(&document), { PDFContentDisplayUse{ page, uses[1]->getId() } });
    QVERIFY(state);
    QVERIFY(isClose(state->matrix, QTransform(2, 0, 0, 2, 110, 20)));
    QCOMPARE(state->lineWidth, 4.0);

    // The use of another form, a node which is no use, a missing node or container, a page inside
    QVERIFY(!PDFContentDisplay::getContainerMatrix(*form, { PDFContentDisplayUse{ page, uses[2]->getId() } }));
    QVERIFY(!PDFContentDisplay::getContainerMatrix(*form, { PDFContentDisplayUse{ page, Documents::findNodes(*page, PDFContentNodeKind::Group)[0]->getId() } }));
    QVERIFY(!PDFContentDisplay::getContainerMatrix(*form, { PDFContentDisplayUse{ page, PDFContentNodeId{ 999 } } }));
    QVERIFY(!PDFContentDisplay::getContainerMatrix(*form, { PDFContentDisplayUse{ nullptr, uses[0]->getId() } }));
    QVERIFY(!PDFContentDisplay::getContainerMatrix(*page, { PDFContentDisplayUse{ form, rectangleId } }));
    QVERIFY(!PDFContentDisplay::getDisplayState(*form, rectangleId, createContext(&document), { PDFContentDisplayUse{ page, uses[2]->getId() } }));

    // An override of the use moves the form: T x CTM of the use = [1 0 0 1 0 5] x [1 0 0 1 100 0]
    PDFContentStateOverride override;
    override.transform = QTransform(1, 0, 0, 1, 0, 5);
    PDFContentContainerPointer movedPage = withOverride(page, uses[1]->getId(), override);
    const std::optional<QTransform> moved = PDFContentDisplay::getContainerMatrix(*form, { PDFContentDisplayUse{ movedPage, uses[1]->getId() } });
    QVERIFY(moved);
    QVERIFY(isClose(*moved, QTransform(2, 0, 0, 2, 110, 25)));
}

void ContentDisplayTest::containerMatrixCycleAndDepth()
{
    // A form, which draws itself: one visited set of the walk refuses the second visit
    const PDFObjectReference selfReference(500, 0);
    PDFContentContainerPointer self = createHandMadeForm(selfReference, QTransform(1, 0, 0, 1, 1, 0), selfReference);
    QVERIFY(!PDFContentDisplay::getContainerMatrix(*self, { PDFContentDisplayUse{ self, PDFContentNodeId{ 2 } } }));

    // Two forms drawing each other: A <- B <- A
    const PDFObjectReference referenceA(501, 0);
    const PDFObjectReference referenceB(502, 0);
    PDFContentContainerPointer formA = createHandMadeForm(referenceA, QTransform(), referenceB);
    PDFContentContainerPointer formB = createHandMadeForm(referenceB, QTransform(), referenceA);
    QVERIFY(PDFContentDisplay::getContainerMatrix(*formA, { PDFContentDisplayUse{ formB, PDFContentNodeId{ 2 } } }));
    QVERIFY(!PDFContentDisplay::getContainerMatrix(*formA, { PDFContentDisplayUse{ formA, PDFContentNodeId{ 2 } }, PDFContentDisplayUse{ formB, PDFContentNodeId{ 2 } } }));

    // A chain of forms C0 <- C1 <- ... <- C33, each /Matrix [1 0 0 1 1 0]: a path of 32 levels gives
    // the sum of 32 translations of the inner containers C0 ... C31, a path of 33 levels is refused
    std::vector<PDFContentContainerPointer> chain;
    for (int i = 0; i <= 33; ++i)
    {
        chain.push_back(createHandMadeForm(PDFObjectReference(1000 + i, 0), QTransform(1, 0, 0, 1, 1, 0), i > 0 ? PDFObjectReference(1000 + i - 1, 0) : PDFObjectReference()));
    }

    auto createPath = [&chain](int levelCount)
    {
        PDFContentDisplayUsePath path;
        for (int i = levelCount; i >= 1; --i)
        {
            path.push_back(PDFContentDisplayUse{ chain[size_t(i)], PDFContentNodeId{ 2 } });
        }
        return path;
    };

    const std::optional<QTransform> deepest = PDFContentDisplay::getContainerMatrix(*chain[0], createPath(PDFContentDisplay::MAXIMUM_USE_DEPTH));
    QVERIFY(deepest);
    QVERIFY(isClose(*deepest, QTransform(1, 0, 0, 1, 32, 0)));
    QVERIFY(!PDFContentDisplay::getContainerMatrix(*chain[0], createPath(PDFContentDisplay::MAXIMUM_USE_DEPTH + 1)));
}

void ContentDisplayTest::containerMatrixOfPatternCell()
{
    // /PU has /Matrix [1 0 0 1 3 3]: the pattern space -> the page (ISO 32000-2, 8.7.3.1). The first
    // path fills with /PU, the second one with /PC, the third one strokes with /PU.
    PDFDocument document = Documents::createTwoTilingPatternsDocument();
    PDFContentContainerPointer page = build(document, pageKey(document));
    const std::vector<PDFContentNodePointer> paths = Documents::findNodes(*page, PDFContentNodeKind::Path);

    const PDFDictionary* resources = document.getDictionaryFromObject(document.getCatalog()->getPage(0)->getResources());
    const PDFObject uncolored = document.getDictionaryFromObject(resources->get("Pattern"))->get("PU");
    PDFContentContainerPointer cell = build(document, PDFContentContainerKey::createPatternCell(uncolored.getReference()));
    QVERIFY(cell);

    const std::optional<QTransform> fill = PDFContentDisplay::getContainerMatrix(*cell, { PDFContentDisplayUse{ page, paths[0]->getId() } });
    const std::optional<QTransform> stroke = PDFContentDisplay::getContainerMatrix(*cell, { PDFContentDisplayUse{ page, paths[2]->getId() } });
    QVERIFY(fill && stroke);
    QVERIFY(isClose(*fill, QTransform(1, 0, 0, 1, 3, 3)));
    QVERIFY(isClose(*stroke, QTransform(1, 0, 0, 1, 3, 3)));
    QVERIFY(!PDFContentDisplay::getContainerMatrix(*cell, { PDFContentDisplayUse{ page, paths[1]->getId() } }));
}

// ---------------------------------------------------------------- item 2

void ContentDisplayTest::boundingBoxOfPaths()
{
    // 1: 4 w, the rectangle x 10 ... 40, y 20 ... 60 stroked with miter joins: half of the width
    //    around it, x 8 ... 42, y 18 ... 62
    // 2: 2 w 2 J (square cap), a line (10 10) - (30 10): x 9 ... 31, y 9 ... 11
    // 3: 0 w, a line (50 50) - (70 50): the thinnest line adds nothing, x 50 ... 70, y 50
    // 4: the rectangle filled: x 10 ... 40, y 20 ... 60
    // 5: 2 w 1 J (round cap), a line (10 100) - (30 100): x 9 ... 31, y 99 ... 101 (the arcs of Qt
    //    are curves: 1e-3)
    // 6: the CTM [2 0 0 1 0 0], 2 w 0 J, a line (10 150) - (30 150): the stroke of the node space,
    //    x 10 ... 30, y 149 ... 151, scaled: x 20 ... 60, y 149 ... 151
    PDFDocument document = Documents::createDocument("4 w 10 20 30 40 re S "
                                                     "2 w 2 J 10 10 m 30 10 l S "
                                                     "0 w 50 50 m 70 50 l S "
                                                     "10 20 30 40 re f "
                                                     "2 w 1 J 10 100 m 30 100 l S "
                                                     "q 2 0 0 1 0 0 cm 2 w 0 J 10 150 m 30 150 l S Q", &Documents::createNoResources);
    PDFContentContainerPointer container = build(document, pageKey(document));
    const std::vector<PDFContentNodePointer> paths = Documents::findNodes(*container, PDFContentNodeKind::Path);
    QCOMPARE(paths.size(), size_t(6));

    const PDFContentDisplayContext context = createContext(&document);
    auto box = [&](size_t index) { return PDFContentDisplay::getBoundingBox(*container, paths[index]->getId(), context); };

    QVERIFY(box(0).isValid);
    QVERIFY(!box(0).isUnknown);
    QVERIFY(isClose(box(0).box, QRectF(8, 18, 34, 44), 1e-9));
    QVERIFY(isClose(box(1).box, QRectF(9, 9, 22, 2), 1e-9));
    QVERIFY(isClose(box(2).box, QRectF(50, 50, 20, 0), 1e-9));
    QVERIFY(isClose(box(3).box, QRectF(10, 20, 30, 40), 1e-9));
    QVERIFY(isClose(box(4).box, QRectF(9, 99, 22, 2), 1e-3));
    QVERIFY(isClose(box(5).box, QRectF(20, 149, 40, 2), 1e-9));

    // An override moves the stroked rectangle by 5 to the right and makes its line 6 wide
    PDFContentStateOverride override;
    override.transform = QTransform(1, 0, 0, 1, 5, 0);
    override.properties[PDFContentStateProperty::LineWidth] = makeReal(6);
    PDFContentContainerPointer changed = withOverride(container, paths[0]->getId(), override);
    QVERIFY(isClose(PDFContentDisplay::getBoundingBox(*changed, paths[0]->getId(), context).box, QRectF(12, 17, 36, 46), 1e-9));

    // The wrap [1 0 0 1 0 10] of the group around the sixth path reaches it (getEffectiveOverride: T =
    // R C R^-1 with R = [2 0 0 1 0 0], C = M = [1 0 0 1 0 10], so T = [1 0 0 1 0 10] in the space of the
    // path): x 20 ... 60, y 159 ... 161 - measured from the group and from the path itself
    const PDFContentNodeId groupId = Documents::findNodes(*container, PDFContentNodeKind::Group)[0]->getId();
    PDFContentStateOverride groupOverride;
    groupOverride.transform = QTransform(1, 0, 0, 1, 0, 10);
    PDFContentContainerPointer wrapped = withOverride(container, groupId, groupOverride);
    QVERIFY(isClose(PDFContentDisplay::getBoundingBox(*wrapped, groupId, context).box, QRectF(20, 159, 40, 2), 1e-9));
    QVERIFY(isClose(PDFContentDisplay::getBoundingBox(*wrapped, paths[5]->getId(), context).box, QRectF(20, 159, 40, 2), 1e-9));

    // An unknown node
    QVERIFY(!PDFContentDisplay::getBoundingBox(*container, PDFContentNodeId{ 999 }, context).isValid);
}

void ContentDisplayTest::boundingBoxOfLeaves()
{
    // The image under [100 0 0 50 50 60]: the unit square x 50 ... 150, y 60 ... 110
    PDFDocument imageDocument = Documents::createSoftMaskImageDocument();
    PDFContentContainerPointer imageContainer = build(imageDocument, pageKey(imageDocument));
    const PDFContentNodeId imageId = Documents::findNodes(*imageContainer, PDFContentNodeKind::Image)[0]->getId();
    QVERIFY(isClose(PDFContentDisplay::getBoundingBox(*imageContainer, imageId, createContext(&imageDocument)).box, QRectF(50, 60, 100, 50), 1e-9));

    // /Fm1: /BBox [0 0 40 30] under /Matrix [2 0 0 2 10 20]: x 10 ... 90, y 20 ... 80; the second use
    // is moved by 100; /Fm2: /BBox [0 0 10 10]
    PDFDocument document = Documents::createFormDocument();
    PDFContentContainerPointer page = build(document, pageKey(document));
    const std::vector<PDFContentNodePointer> uses = Documents::findNodes(*page, PDFContentNodeKind::FormUse);
    const PDFContentDisplayContext context = createContext(&document);
    QVERIFY(isClose(PDFContentDisplay::getBoundingBox(*page, uses[0]->getId(), context).box, QRectF(10, 20, 80, 60), 1e-9));
    QVERIFY(isClose(PDFContentDisplay::getBoundingBox(*page, uses[1]->getId(), context).box, QRectF(110, 20, 80, 60), 1e-9));
    QVERIFY(isClose(PDFContentDisplay::getBoundingBox(*page, uses[2]->getId(), context).box, QRectF(0, 0, 10, 10), 1e-9));

    // A rotation by 90 degrees of the use: the box of the form is turned exactly (x' = -y, y' = x):
    // [10 90] x [20 80] -> x -80 ... -20, y 10 ... 90 (not the box of the box)
    PDFContentStateOverride rotation;
    rotation.transform = QTransform(0, 1, -1, 0, 0, 0);
    PDFContentContainerPointer rotated = withOverride(page, uses[0]->getId(), rotation);
    QVERIFY(isClose(PDFContentDisplay::getBoundingBox(*rotated, uses[0]->getId(), context).box, QRectF(-80, 10, 60, 80), 1e-9));

    // Without the document the box of the builder is moved by the override D = CTM^-1 x T x CTM (the
    // CTM is the identity): the same here
    QVERIFY(isClose(PDFContentDisplay::getBoundingBox(*rotated, uses[0]->getId(), createContext(nullptr)).box, QRectF(-80, 10, 60, 80), 1e-9));

    // A Type 3 text (stage E2, FX11: the outlines of the glyph procedures): /T3 10 Tf at (20 30), the
    // glyph space is 0.01 x 10 = 0.1 of the page. A (the square [0 0 50 50]) covers x 20 ... 25,
    // y 30 ... 35; B begins at 20 + 0.6 x 10 = 26, the bar [0 0 20 100] covers x 26 ... 28, y 30 ... 40.
    PDFDocument textDocument = Documents::createFontsDocument("BT /T3 10 Tf 20 30 Td (AB) Tj ET");
    PDFContentContainerPointer textContainer = build(textDocument, pageKey(textDocument));
    const PDFContentNodeId textId = Documents::findNodes(*textContainer, PDFContentNodeKind::TextObject)[0]->getId();
    const PDFContentNodeId showId = Documents::findNodes(*textContainer, PDFContentNodeKind::TextShow)[0]->getId();
    QVERIFY(isClose(PDFContentDisplay::getBoundingBox(*textContainer, textId, createContext(&textDocument)).box, QRectF(20, 30, 8, 10), 1e-9));
    QVERIFY(isClose(PDFContentDisplay::getBoundingBox(*textContainer, showId, createContext(&textDocument)).box, QRectF(20, 30, 8, 10), 1e-9));

    // Without the document no procedure runs: the cells, x 20 ... 34 (A 6, B 8 wide), y 28 ... 40
    // (from 0.2 x 10 below the base line to 10 above it)
    QVERIFY(isClose(PDFContentDisplay::getBoundingBox(*textContainer, textId, createContext(nullptr)).box, QRectF(20, 28, 14, 12), 1e-9));
}

void ContentDisplayTest::boundingBoxOfGroupsAndUnknown()
{
    // The page of createFormDocument: the union of the three uses, x 0 ... 190, y 0 ... 80
    PDFDocument document = Documents::createFormDocument();
    PDFContentContainerPointer page = build(document, pageKey(document));
    const PDFContentDisplayBox rootBox = PDFContentDisplay::getBoundingBox(*page, page->getRoot()->getId(), createContext(&document));
    QVERIFY(rootBox.isValid);
    QVERIFY(!rootBox.isUnknown);
    QVERIFY(isClose(rootBox.box, QRectF(0, 0, 190, 80), 1e-9));

    // An unknown operator: an Opaque node without a box - the extent is unknown, also for the root;
    // the box of the root is the rectangle; a state run has no box
    PDFDocument opaqueDocument = Documents::createDocument("0 0 10 10 re f 1 2 xyz 1 0 0 rg", &Documents::createNoResources);
    PDFContentContainerPointer opaque = build(opaqueDocument, pageKey(opaqueDocument));
    const std::vector<PDFContentNodePointer> opaqueNodes = Documents::findNodes(*opaque, PDFContentNodeKind::Opaque);
    QCOMPARE(opaqueNodes.size(), size_t(1));
    const PDFContentDisplayBox opaqueBox = PDFContentDisplay::getBoundingBox(*opaque, opaqueNodes[0]->getId(), createContext(&opaqueDocument));
    QVERIFY(opaqueBox.isValid);
    QVERIFY(opaqueBox.isUnknown);
    QVERIFY(opaqueBox.box.isNull());
    const PDFContentDisplayBox opaqueRoot = PDFContentDisplay::getBoundingBox(*opaque, opaque->getRoot()->getId(), createContext(&opaqueDocument));
    QVERIFY(opaqueRoot.isUnknown);
    QVERIFY(isClose(opaqueRoot.box, QRectF(0, 0, 10, 10), 1e-9));
    const PDFContentDisplayBox stateBox = PDFContentDisplay::getBoundingBox(*opaque, Documents::findNodes(*opaque, PDFContentNodeKind::StateRun)[0]->getId(), createContext(&opaqueDocument));
    QVERIFY(stateBox.isValid && !stateBox.isUnknown && stateBox.box.isNull());
}

void ContentDisplayTest::boundingBoxOfShading()
{
    // sh paints the clip region (ISO 32000-2, 8.7.4.2): /Sh1 has no /BBox, /Sh2 has [0 0 50 50]
    //  1: /Sh1 under the clip [0 0 30 40]: x 0 ... 30, y 0 ... 40
    //  2: /Sh1 without a clip: unknown
    //  3: /Sh2 without a clip: its box x 0 ... 50, y 0 ... 50
    //  4: /Sh2 under the clip [20 20 100 10]: the intersection x 20 ... 50, y 20 ... 30
    PDFDocument document = createShadingDocument("q 0 0 30 40 re W n /Sh1 sh Q /Sh1 sh /Sh2 sh q 20 20 100 10 re W n /Sh2 sh Q");
    PDFContentContainerPointer container = build(document, pageKey(document));
    const std::vector<PDFContentNodePointer> shadings = Documents::findNodes(*container, PDFContentNodeKind::Shading);
    QCOMPARE(shadings.size(), size_t(4));

    const PDFContentDisplayContext context = createContext(&document);
    const PDFContentDisplayBox first = PDFContentDisplay::getBoundingBox(*container, shadings[0]->getId(), context);
    QVERIFY(!first.isUnknown);
    QVERIFY(isClose(first.box, QRectF(0, 0, 30, 40), 1e-9));
    const PDFContentDisplayBox second = PDFContentDisplay::getBoundingBox(*container, shadings[1]->getId(), context);
    QVERIFY(second.isUnknown);
    QVERIFY(second.box.isNull());
    QVERIFY(isClose(PDFContentDisplay::getBoundingBox(*container, shadings[2]->getId(), context).box, QRectF(0, 0, 50, 50), 1e-9));
    QVERIFY(isClose(PDFContentDisplay::getBoundingBox(*container, shadings[3]->getId(), context).box, QRectF(20, 20, 30, 10), 1e-9));

    // Without the document only the clip is known
    QVERIFY(PDFContentDisplay::getBoundingBox(*container, shadings[2]->getId(), createContext(nullptr)).isUnknown);
}

void ContentDisplayTest::boundingBoxThroughUses()
{
    // The rectangle [5 5 25 15] of /Fm1 through the second use [2 0 0 2 110 20]: x 120 ... 160, y 30 ... 50;
    // the root of the form (its rectangle) too
    PDFDocument document = Documents::createFormDocument();
    PDFContentContainerPointer page = build(document, pageKey(document));
    const std::vector<PDFContentNodePointer> uses = Documents::findNodes(*page, PDFContentNodeKind::FormUse);
    PDFContentContainerPointer form = build(document, PDFContentContainerKey::createForm(uses[0]->getData().xobject));
    const PDFContentNodeId rectangleId = Documents::findNodes(*form, PDFContentNodeKind::Path)[0]->getId();
    const PDFContentDisplayUsePath path = { PDFContentDisplayUse{ page, uses[1]->getId() } };

    QVERIFY(isClose(PDFContentDisplay::getBoundingBox(*form, rectangleId, createContext(&document), path).box, QRectF(120, 30, 40, 20), 1e-9));
    QVERIFY(isClose(PDFContentDisplay::getBoundingBox(*form, form->getRoot()->getId(), createContext(&document), path).box, QRectF(120, 30, 40, 20), 1e-9));

    // A path, which does not lead to the form: no box
    QVERIFY(!PDFContentDisplay::getBoundingBox(*form, rectangleId, createContext(&document), { PDFContentDisplayUse{ page, uses[2]->getId() } }).isValid);
}

// ---------------------------------------------------------------- item 3

void ContentDisplayTest::textGlyphs()
{
    // /F1 10 Tf, 50 Tz (Th = 0.5), 3 Ts, Td (20 30). The widths of /F1: A 700, B 650 (Documents).
    //  A: Tm = [1 0 0 1 20 30]; glyph space -> page [Th 0 0 1 0 Ts] x Tm = [0.5 0 0 1 20 33];
    //     the cell x 0 ... 0.7 x 10 = 7, y -2 ... 10
    //  B: Tm moves by tx = (0.7 x 10) x 0.5 = 3.5 (9.4.4): [1 0 0 1 23.5 30], glyph [0.5 0 0 1 23.5 33];
    //     the cell x 0 ... 6.5
    PDFDocument document = Documents::createFontsDocument("BT /F1 10 Tf 50 Tz 3 Ts 20 30 Td (AB) Tj ET");
    PDFContentContainerPointer container = build(document, pageKey(document));
    const PDFContentNodeId textId = Documents::findNodes(*container, PDFContentNodeKind::TextObject)[0]->getId();
    const PDFContentDisplayTextPointer text = PDFContentDisplay::getText(*container, textId, createContext(&document));
    QVERIFY(text);
    QCOMPARE(text->node, textId);
    QCOMPARE(text->runs.size(), size_t(1));
    QCOMPARE(text->glyphs.size(), size_t(2));
    QCOMPARE(text->runs[0].firstGlyph, size_t(0));
    QCOMPARE(text->runs[0].glyphCount, size_t(2));
    QVERIFY(!text->runs[0].isType3);
    QVERIFY(!text->runs[0].isVertical);

    const PDFContentDisplayGlyph& a = text->glyphs[0];
    const PDFContentDisplayGlyph& b = text->glyphs[1];
    QVERIFY(isClose(a.textMatrix, QTransform(1, 0, 0, 1, 20, 30)));
    QVERIFY(isClose(a.matrix, QTransform(0.5, 0, 0, 1, 20, 33)));
    QVERIFY(isClose(a.cell, QRectF(0, -2, 7, 12), 1e-9));
    QCOMPARE(a.unicode, QString("A"));
    QCOMPARE(a.code, 65u);
    QCOMPARE(a.codeBytes, QByteArray("A"));
    QCOMPARE(a.itemIndex, size_t(0));
    QVERIFY(isClose(b.textMatrix, QTransform(1, 0, 0, 1, 23.5, 30)));
    QVERIFY(isClose(b.matrix, QTransform(0.5, 0, 0, 1, 23.5, 33)));
    QVERIFY(isClose(b.cell, QRectF(0, -2, 6.5, 12), 1e-9));
    QCOMPARE(b.unicode, QString("B"));

    // One line; the base line from the origin of A to the end of the cell of B (6.5 x 0.5 = 3.25)
    QCOMPARE(text->lines.size(), size_t(1));
    QCOMPARE(text->lines[0].glyphCount, size_t(2));
    QVERIFY(isClose(text->lines[0].baseline.p1(), QPointF(20, 30)));
    QVERIFY(isClose(text->lines[0].baseline.p2(), QPointF(26.75, 30)));
    QVERIFY(isClose(text->lines[0].matrix, QTransform(1, 0, 0, 1, 20, 30)));

    // A negative font size mirrors the glyph space: [Th s 0 0 s 0 Ts] with s = -1; the cell keeps |Tfs|
    PDFDocument negativeDocument = Documents::createFontsDocument("BT /F1 -10 Tf (A) Tj ET");
    PDFContentContainerPointer negative = build(negativeDocument, pageKey(negativeDocument));
    const PDFContentDisplayTextPointer negativeText = PDFContentDisplay::getText(*negative, Documents::findNodes(*negative, PDFContentNodeKind::TextObject)[0]->getId(), createContext(&negativeDocument));
    QVERIFY(negativeText && negativeText->glyphs.size() == 1);
    QVERIFY(isClose(negativeText->glyphs[0].matrix, QTransform(-1, 0, 0, -1, 0, 0)));
    QVERIFY(isClose(negativeText->glyphs[0].cell, QRectF(0, -2, 7, 12), 1e-9));

    // A node, which is no text object
    QVERIFY(!PDFContentDisplay::getText(*container, Documents::findNodes(*container, PDFContentNodeKind::TextShow)[0]->getId(), createContext(&document)));
    QVERIFY(!PDFContentDisplay::getText(*container, PDFContentNodeId{ 999 }, createContext(&document)));
}

void ContentDisplayTest::textLines()
{
    // A B at (20 100); Td (0 -12): C at (20 88) begins a line; Td (5 0): D at (25 88) on the same base
    // line; 2 Ts: E raised (the rise is not a new line); a TJ with a spacer keeps the line
    PDFDocument document = Documents::createFontsDocument("BT /F1 10 Tf 20 100 Td (AB) Tj 0 -12 Td (A) Tj 5 0 Td (B) Tj 2 Ts (A) Tj [(B) -500 (A)] TJ ET");
    PDFContentContainerPointer container = build(document, pageKey(document));
    const PDFContentDisplayTextPointer text = PDFContentDisplay::getText(*container, Documents::findNodes(*container, PDFContentNodeKind::TextObject)[0]->getId(), createContext(&document));
    QVERIFY(text);
    QCOMPARE(text->glyphs.size(), size_t(7));
    QCOMPARE(text->lines.size(), size_t(2));
    QCOMPARE(text->lines[0].firstGlyph, size_t(0));
    QCOMPARE(text->lines[0].glyphCount, size_t(2));
    QCOMPARE(text->lines[1].firstGlyph, size_t(2));
    QCOMPARE(text->lines[1].glyphCount, size_t(5));
    QVERIFY(isClose(text->glyphs[2].textMatrix, QTransform(1, 0, 0, 1, 20, 88)));
    QVERIFY(isClose(text->glyphs[3].textMatrix, QTransform(1, 0, 0, 1, 25, 88)));

    // The TJ: B, the spacer (item 1), A (item 2)
    QCOMPARE(text->glyphs[6].itemIndex, size_t(2));
    QCOMPARE(text->runs.size(), size_t(5));
}

void ContentDisplayTest::textLineTolerance()
{
    // The tolerance of a base line is 0.1 % of the font size: 0.01 for 10 Tf.
    // A at y 100; B at 100.009 (0.009 from A: the same line); C at 100.011 (0.002 from B: the same
    // line); D at 100.022 (0.011 from C: a new line)
    PDFDocument document = Documents::createFontsDocument("BT /F1 10 Tf 20 100 Td (A) Tj 0 0.009 Td (B) Tj 0 0.002 Td (A) Tj 0 0.011 Td (B) Tj ET");
    PDFContentContainerPointer container = build(document, pageKey(document));
    const PDFContentDisplayTextPointer text = PDFContentDisplay::getText(*container, Documents::findNodes(*container, PDFContentNodeKind::TextObject)[0]->getId(), createContext(&document));
    QVERIFY(text);
    QCOMPARE(text->lines.size(), size_t(2));
    QCOMPARE(text->lines[0].glyphCount, size_t(3));
    QCOMPARE(text->lines[1].glyphCount, size_t(1));
}

void ContentDisplayTest::textLineDirection()
{
    // Turned by 90 degrees: Tm = [0 1 -1 0 50 50], the x axis of the text goes up. A at (50 50), B at
    // (50 57) (the advance 7 along the axis), the end of the cell of B at (50 63.5): one line
    PDFDocument document = Documents::createFontsDocument("BT /F1 10 Tf 0 1 -1 0 50 50 Tm (AB) Tj ET");
    PDFContentContainerPointer container = build(document, pageKey(document));
    const PDFContentDisplayTextPointer text = PDFContentDisplay::getText(*container, Documents::findNodes(*container, PDFContentNodeKind::TextObject)[0]->getId(), createContext(&document));
    QVERIFY(text);
    QCOMPARE(text->lines.size(), size_t(1));
    QVERIFY(isClose(text->glyphs[1].textMatrix, QTransform(0, 1, -1, 0, 50, 57)));
    QVERIFY(isClose(text->lines[0].baseline.p1(), QPointF(50, 50)));
    QVERIFY(isClose(text->lines[0].baseline.p2(), QPointF(50, 63.5)));

    // The line space is the text space of A. With the Type 3 font /T3 (review R5-10) the rectangle is
    // exact - the union of the cells and of the outlines: A (w0 0.6) has the cell x 0 ... 6, B (w0 0.8)
    // begins at 6 and ends at 14; y -2 ... 10 (-0.2 |Tfs| ... |Tfs|); the outlines (stage E2, FX11: the
    // square [0 0 5 5] of A, the bar [6 0 8 10] of B) are inside of the cells. The base line goes from
    // (50 50) to the end of B along the turned x axis: (50 64). The box on the page is the union of the
    // outlines turned by (x, y) -> (50 - y, 50 + x): A x 45 ... 50, y 50 ... 55; B x 40 ... 50,
    // y 56 ... 58 - x 40 ... 50, y 50 ... 58.
    PDFDocument type3Document = Documents::createFontsDocument("BT /T3 10 Tf 0 1 -1 0 50 50 Tm (AB) Tj ET");
    PDFContentContainerPointer type3 = build(type3Document, pageKey(type3Document));
    const PDFContentDisplayTextPointer type3Text = PDFContentDisplay::getText(*type3, Documents::findNodes(*type3, PDFContentNodeKind::TextObject)[0]->getId(), createContext(&type3Document));
    QVERIFY(type3Text);
    QCOMPARE(type3Text->lines.size(), size_t(1));
    QVERIFY(isClose(type3Text->lines[0].rectangle, QRectF(0, -2, 14, 12), 1e-9));
    QVERIFY(isClose(type3Text->lines[0].baseline.p2(), QPointF(50, 64)));
    QVERIFY(isClose(type3Text->lines[0].boundingBox, QRectF(40, 50, 10, 8), 1e-9));

    // A mirrored text matrix reverses the x axis: B begins a new line, though on the same base line
    PDFDocument mirroredDocument = Documents::createFontsDocument("BT /F1 10 Tf 1 0 0 1 0 50 Tm (A) Tj -1 0 0 1 100 50 Tm (B) Tj ET");
    PDFContentContainerPointer mirrored = build(mirroredDocument, pageKey(mirroredDocument));
    const PDFContentDisplayTextPointer mirroredText = PDFContentDisplay::getText(*mirrored, Documents::findNodes(*mirrored, PDFContentNodeKind::TextObject)[0]->getId(), createContext(&mirroredDocument));
    QVERIFY(mirroredText);
    QCOMPARE(mirroredText->lines.size(), size_t(2));

    // A rotation by a small angle (tan = 0.002 > 0.001): a new line
    PDFDocument slantedDocument = Documents::createFontsDocument("BT /F1 10 Tf 1 0 0 1 0 50 Tm (A) Tj 1 0.002 0 1 7 50 Tm (B) Tj ET");
    PDFContentContainerPointer slanted = build(slantedDocument, pageKey(slantedDocument));
    const PDFContentDisplayTextPointer slantedText = PDFContentDisplay::getText(*slanted, Documents::findNodes(*slanted, PDFContentNodeKind::TextObject)[0]->getId(), createContext(&slantedDocument));
    QVERIFY(slantedText);
    QCOMPARE(slantedText->lines.size(), size_t(2));
}

void ContentDisplayTest::textVertical()
{
    // /FV: /Identity-V, the vertical displacement w1 of the CID 65 is -0.7 (Documents): A at (50 100),
    // the next A at (50 93) - one column; Td (20 0) from the line start (50 100): A at (70 100), a new
    // column. The base line of a column goes from its first to its last origin.
    PDFDocument document = Documents::createFontsDocument("BT /FV 10 Tf 50 100 Td <00410041> Tj 20 0 Td <0041> Tj ET");
    PDFContentContainerPointer container = build(document, pageKey(document));
    const PDFContentDisplayTextPointer text = PDFContentDisplay::getText(*container, Documents::findNodes(*container, PDFContentNodeKind::TextObject)[0]->getId(), createContext(&document));
    QVERIFY(text);
    QCOMPARE(text->glyphs.size(), size_t(3));
    QVERIFY(text->runs[0].isVertical);
    QVERIFY(isClose(text->glyphs[1].textMatrix, QTransform(1, 0, 0, 1, 50, 93)));
    QCOMPARE(text->lines.size(), size_t(2));
    QVERIFY(text->lines[0].isVertical);
    QCOMPARE(text->lines[0].glyphCount, size_t(2));
    QVERIFY(isClose(text->lines[0].baseline.p1(), QPointF(50, 100)));
    QVERIFY(isClose(text->lines[0].baseline.p2(), QPointF(50, 93)));
}

void ContentDisplayTest::textFlags()
{
    // 3 Tr: invisible; 7 Tr: clipping; a Type 3 font is neither (ISO 32000-2, 9.3.6). The text state
    // outlives ET (9.3.1): the last object sets 0 Tr itself.
    PDFDocument document = Documents::createFontsDocument("BT /F1 10 Tf 3 Tr (A) Tj ET BT /F1 10 Tf 7 Tr (A) Tj ET BT /T3 10 Tf 3 Tr (A) Tj ET BT /F1 10 Tf 0 Tr (A) Tj 3 Tr (B) Tj ET");
    PDFContentContainerPointer container = build(document, pageKey(document));
    const std::vector<PDFContentNodePointer> texts = Documents::findNodes(*container, PDFContentNodeKind::TextObject);
    QCOMPARE(texts.size(), size_t(4));
    const PDFContentDisplayContext context = createContext(&document);

    const PDFContentDisplayTextPointer invisible = PDFContentDisplay::getText(*container, texts[0]->getId(), context);
    QVERIFY(invisible->isInvisible);
    QVERIFY(!invisible->isClipping);
    QVERIFY(invisible->lines[0].isInvisible);

    const PDFContentDisplayTextPointer clipping = PDFContentDisplay::getText(*container, texts[1]->getId(), context);
    QVERIFY(!clipping->isInvisible);
    QVERIFY(clipping->isClipping);
    QVERIFY(clipping->lines[0].isClipping);

    const PDFContentDisplayTextPointer type3 = PDFContentDisplay::getText(*container, texts[2]->getId(), context);
    QVERIFY(type3->runs[0].isType3);
    QVERIFY(!type3->isInvisible);
    QVERIFY(isClose(type3->glyphs[0].cell, QRectF(0, -2, 6, 12), 1e-9));

    // Its glyph is drawn (stage E2, FX11): the square [0 0 50 50] of the procedure x 0.01 x 10
    QVERIFY(type3->glyphs[0].outline != nullptr);
    QVERIFY(isClose(type3->glyphs[0].outline->getBoundingRect(), QRectF(0, 0, 5, 5), 1e-9));

    // A visible A and an invisible B on one line: the line is not invisible
    const PDFContentDisplayTextPointer mixed = PDFContentDisplay::getText(*container, texts[3]->getId(), context);
    QCOMPARE(mixed->lines.size(), size_t(1));
    QVERIFY(!mixed->lines[0].isInvisible);
    QVERIFY(!mixed->isInvisible);
    QVERIFY(mixed->runs[1].isInvisible);
}

void ContentDisplayTest::textOverride()
{
    // The wrap of the text object [1 0 0 1 5 0] moves its glyphs: A at (25 30)
    PDFDocument document = Documents::createFontsDocument("BT /F1 10 Tf 20 30 Td (A) Tj ET");
    PDFContentContainerPointer container = build(document, pageKey(document));
    const PDFContentNodeId textId = Documents::findNodes(*container, PDFContentNodeKind::TextObject)[0]->getId();
    PDFContentStateOverride override;
    override.transform = QTransform(1, 0, 0, 1, 5, 0);
    override.properties[PDFContentStateProperty::FillColor] = makeColor("DeviceRGB", { 0, 0, 1 });
    PDFContentContainerPointer changed = withOverride(container, textId, override);

    const PDFContentDisplayTextPointer text = PDFContentDisplay::getText(*changed, textId, createContext(&document));
    QVERIFY(text);
    QVERIFY(isClose(text->glyphs[0].textMatrix, QTransform(1, 0, 0, 1, 25, 30)));
    QVERIFY(isRgb(text->runs[0].state.fillColor.color, 0, 0, 255));

    // The text keeps exactly the realized fonts of its shows (review R5-10: the outlines of its
    // glyphs point into them), each once
    std::vector<PDFRealizedFontPointer> expectedFonts;
    for (const PDFContentNodePointer& show : Documents::findNodes(*changed, PDFContentNodeKind::TextShow))
    {
        const PDFRealizedFontPointer& font = show->getData().textState.realizedFont;
        if (font && std::find(expectedFonts.cbegin(), expectedFonts.cend(), font) == expectedFonts.cend())
        {
            expectedFonts.push_back(font);
        }
    }
    QVERIFY(text->realizedFonts == expectedFonts);

    // The glyph box moved by the wrap, exact for the Type 3 font /T3 (stage E2, FX11: the outline of
    // its procedure): A at (20 30) has the square [0 0 50 50] x 0.01 x 10 = x 0 ... 5, y 0 ... 5,
    // moved by [1 0 0 1 5 0]: x 25 ... 30, y 30 ... 35
    PDFDocument type3Document = Documents::createFontsDocument("BT /T3 10 Tf 20 30 Td (A) Tj ET");
    PDFContentContainerPointer type3 = build(type3Document, pageKey(type3Document));
    const PDFContentNodeId type3Id = Documents::findNodes(*type3, PDFContentNodeKind::TextObject)[0]->getId();
    PDFContentContainerPointer type3Changed = withOverride(type3, type3Id, override);
    QVERIFY(isClose(PDFContentDisplay::getBoundingBox(*type3, type3Id, createContext(&type3Document)).box, QRectF(20, 30, 5, 5), 1e-9));
    QVERIFY(isClose(PDFContentDisplay::getBoundingBox(*type3Changed, type3Id, createContext(&type3Document)).box, QRectF(25, 30, 5, 5), 1e-9));
    const PDFContentDisplayTextPointer type3Text = PDFContentDisplay::getText(*type3Changed, type3Id, createContext(&type3Document));
    QVERIFY(type3Text && isClose(type3Text->boundingBox, QRectF(25, 30, 5, 5), 1e-9));

    // A show inside of a marked content of the text object counts to its box: B (w0 0.8) behind A
    // at x 26, its bar [0 0 20 100] x 0.1: x 26 ... 28, y 30 ... 40
    PDFDocument markedDocument = Documents::createFontsDocument("BT /T3 10 Tf 20 30 Td (A) Tj /Span BMC (B) Tj EMC ET");
    PDFContentContainerPointer marked = build(markedDocument, pageKey(markedDocument));
    QVERIFY(isClose(PDFContentDisplay::getBoundingBox(*marked, Documents::findNodes(*marked, PDFContentNodeKind::TextObject)[0]->getId(), createContext(&markedDocument)).box, QRectF(20, 30, 8, 10), 1e-9));
}

void ContentDisplayTest::textThreads()
{
    // Eight threads read one container at once (the canvas and the workers): every result is the
    // one of this thread
    PDFDocument document = Documents::createFontsDocument("BT /F1 10 Tf 20 100 Td (AB) Tj 0 -12 Td (AB) Tj ET 0 0 10 10 re S");
    PDFContentContainerPointer container = build(document, pageKey(document));
    const PDFContentNodeId textId = Documents::findNodes(*container, PDFContentNodeKind::TextObject)[0]->getId();
    const PDFContentDisplayTextPointer expected = PDFContentDisplay::getText(*container, textId, createContext(&document));
    const QRectF expectedBox = PDFContentDisplay::getBoundingBox(*container, container->getRoot()->getId(), createContext(&document)).box;

    std::atomic<int> failures = 0;
    std::vector<std::thread> threads;
    for (int i = 0; i < 8; ++i)
    {
        threads.emplace_back([&]()
        {
            for (int j = 0; j < 50; ++j)
            {
                const PDFContentDisplayTextPointer text = PDFContentDisplay::getText(*container, textId, createContext(&document));
                const QRectF box = PDFContentDisplay::getBoundingBox(*container, container->getRoot()->getId(), createContext(&document)).box;
                if (!text || text->lines.size() != expected->lines.size() || text->glyphs.size() != expected->glyphs.size() || box != expectedBox ||
                    text->glyphs[3].matrix != expected->glyphs[3].matrix)
                {
                    ++failures;
                }
            }
        });
    }
    for (std::thread& thread : threads)
    {
        thread.join();
    }
    QCOMPARE(failures.load(), 0);
    QCOMPARE(expected->lines.size(), size_t(2));
}

// ---------------------------------------------------------------- item 4

void ContentDisplayTest::imageOfXObject()
{
    // The image of createSoftMaskImageDocument: 2 x 2 DeviceRGB, the samples FF0000 00FF00 / 0000FF
    // FFFF00 - the first row is the top of the image (ISO 32000-2, 8.9.3): red, green / blue, yellow;
    // drawn under [100 0 0 50 50 60]
    PDFDocument document = Documents::createSoftMaskImageDocument();
    const PDFContentDisplayImage image = decodeFirstImage(document, PDFContentDisplayImageOptions(), nullptr);
    QCOMPARE(image.status, PDFContentDisplayImage::Status::Decoded);
    QCOMPARE(image.image.size(), QSize(2, 2));
    QCOMPARE(image.sourceSize, QSize(2, 2));
    QVERIFY(!image.isImageMask);
    QCOMPARE(getPixel(image.image, 0, 0), QByteArray("255 0 0 255"));
    QCOMPARE(getPixel(image.image, 1, 0), QByteArray("0 255 0 255"));
    QCOMPARE(getPixel(image.image, 0, 1), QByteArray("0 0 255 255"));
    QCOMPARE(getPixel(image.image, 1, 1), QByteArray("255 255 0 255"));
    QVERIFY(isClose(image.matrix, QTransform(100, 0, 0, 50, 50, 60)));
}

void ContentDisplayTest::imageDecodeAndMasks()
{
    const Documents::DictionaryEntries rgb = { { "Width", PDFObject::createInteger(2) }, { "Height", PDFObject::createInteger(1) },
                                               { "ColorSpace", PDFObject::createName("DeviceRGB") }, { "BitsPerComponent", PDFObject::createInteger(8) } };

    // /Decode [1 0 1 0 1 0] inverts the samples (8.9.5.2): FF0000 -> cyan, 000000 -> white
    {
        Documents::DictionaryEntries entries = rgb;
        entries.emplace_back("Decode", Documents::createIntegerArrayObject({ 1, 0, 1, 0, 1, 0 }));
        PDFDocument document = createImageDocument("q 10 0 0 10 0 0 cm /Im0 Do Q", { { entries, QByteArray("\xFF\x00\x00\x00\x00\x00", 6) } });
        const PDFContentDisplayImage image = decodeFirstImage(document, PDFContentDisplayImageOptions(), nullptr);
        QCOMPARE(image.status, PDFContentDisplayImage::Status::Decoded);
        QCOMPARE(getPixel(image.image, 0, 0), QByteArray("0 255 255 255"));
        QCOMPARE(getPixel(image.image, 1, 0), QByteArray("255 255 255 255"));
    }

    // /SMask 2 x 1 DeviceGray FF 00: the first pixel opaque, the second one transparent (11.6.5.3)
    {
        PDFDocument document = Documents::createDocument("q 10 0 0 10 0 0 cm /Im0 Do Q", [&rgb](PDFDocumentBuilder* builder)
        {
            PDFObject mask = Documents::addStreamObject(builder, { { "Type", PDFObject::createName("XObject") }, { "Subtype", PDFObject::createName("Image") },
                                                                   { "Width", PDFObject::createInteger(2) }, { "Height", PDFObject::createInteger(1) },
                                                                   { "ColorSpace", PDFObject::createName("DeviceGray") }, { "BitsPerComponent", PDFObject::createInteger(8) } },
                                                        QByteArray("\xFF\x00", 2));
            Documents::DictionaryEntries entries = { { "Type", PDFObject::createName("XObject") }, { "Subtype", PDFObject::createName("Image") } };
            for (const auto& entry : rgb)
            {
                entries.push_back(entry);
            }
            entries.emplace_back("SMask", mask);
            PDFDictionaryBuilder resources;
            resources.addEntry(PDFInplaceOrMemoryString("XObject"), Documents::createDictionaryObject({ { "Im0", Documents::addStreamObject(builder, std::move(entries), QByteArray("\xFF\x00\x00\xFF\x00\x00", 6)) } }));
            return resources;
        });
        const PDFContentDisplayImage image = decodeFirstImage(document, PDFContentDisplayImageOptions(), nullptr);
        QCOMPARE(image.status, PDFContentDisplayImage::Status::Decoded);
        QCOMPARE(getPixel(image.image, 0, 0), QByteArray("255 0 0 255"));
        QCOMPARE(image.image.pixelColor(1, 0).alpha(), 0);
    }

    // /Mask [0 0 255 255 0 0]: the color key masks the green pixel (8.9.6.4)
    {
        Documents::DictionaryEntries entries = rgb;
        entries.emplace_back("Mask", Documents::createIntegerArrayObject({ 0, 0, 255, 255, 0, 0 }));
        PDFDocument document = createImageDocument("q 10 0 0 10 0 0 cm /Im0 Do Q", { { entries, QByteArray("\xFF\x00\x00\x00\xFF\x00", 6) } });
        const PDFContentDisplayImage image = decodeFirstImage(document, PDFContentDisplayImageOptions(), nullptr);
        QCOMPARE(image.status, PDFContentDisplayImage::Status::Decoded);
        QCOMPARE(getPixel(image.image, 0, 0), QByteArray("255 0 0 255"));
        QCOMPARE(image.image.pixelColor(1, 0).alpha(), 0);
    }

    // /ImageMask: the samples 0 1 (the byte 0x40); with /Decode [0 1] the sample 0 paints (8.9.6.2) -
    // in the fill color of the node, here blue from "0 0 1 rg"
    {
        PDFDocument document = createImageDocument("0 0 1 rg q 10 0 0 10 0 0 cm /Im0 Do Q", { { { { "Width", PDFObject::createInteger(2) }, { "Height", PDFObject::createInteger(1) },
                                                                                                 { "ImageMask", PDFObject::createBool(true) } }, QByteArray("\x40", 1) } });
        const PDFContentDisplayImage image = decodeFirstImage(document, PDFContentDisplayImageOptions(), nullptr);
        QCOMPARE(image.status, PDFContentDisplayImage::Status::Decoded);
        QVERIFY(image.isImageMask);
        QCOMPARE(getPixel(image.image, 0, 0), QByteArray("0 0 255 255"));
        QCOMPARE(image.image.pixelColor(1, 0).alpha(), 0);

        // The fill color of an override paints the mask: red
        PDFContentContainerPointer container = build(document, pageKey(document));
        const PDFContentNodeId imageId = Documents::findNodes(*container, PDFContentNodeKind::Image)[0]->getId();
        PDFContentStateOverride override;
        override.properties[PDFContentStateProperty::FillColor] = makeColor("DeviceRGB", { 1, 0, 0 });
        const PDFContentDisplayImage recolored = PDFContentDisplay::decodeImage(&document, withOverride(container, imageId, override), imageId, PDFContentDisplayImageOptions(), nullptr);
        QCOMPARE(recolored.status, PDFContentDisplayImage::Status::Decoded);
        QCOMPARE(getPixel(recolored.image, 0, 0), QByteArray("255 0 0 255"));
    }
}

void ContentDisplayTest::imageInlineAndForm()
{
    // An inline image 2 x 1 (abbreviated keys, 8.9.7): red, green
    QByteArray content = "q 10 0 0 10 20 30 cm BI /W 2 /H 1 /CS /RGB /BPC 8 ID ";
    content += QByteArray("\xFF\x00\x00\x00\xFF\x00", 6);
    content += " EI Q";
    PDFDocument document = Documents::createDocument(content, &Documents::createNoResources);
    const PDFContentDisplayImage image = decodeFirstImage(document, PDFContentDisplayImageOptions(), nullptr);
    QCOMPARE(image.status, PDFContentDisplayImage::Status::Decoded);
    QCOMPARE(image.image.size(), QSize(2, 1));
    QCOMPARE(getPixel(image.image, 0, 0), QByteArray("255 0 0 255"));
    QCOMPARE(getPixel(image.image, 1, 0), QByteArray("0 255 0 255"));
    QVERIFY(isClose(image.matrix, QTransform(10, 0, 0, 10, 20, 30)));

    // An image of a form with resources of its own: the names of the form, not of the page (the
    // page has no /ImF)
    PDFDocument formDocument = Documents::createDocument("/Fm Do", [](PDFDocumentBuilder* builder)
    {
        PDFObject image = Documents::addStreamObject(builder, { { "Type", PDFObject::createName("XObject") }, { "Subtype", PDFObject::createName("Image") },
                                                                { "Width", PDFObject::createInteger(1) }, { "Height", PDFObject::createInteger(1) },
                                                                { "ColorSpace", PDFObject::createName("DeviceGray") }, { "BitsPerComponent", PDFObject::createInteger(8) } },
                                                     QByteArray("\x00", 1));
        PDFObject form = Documents::addStreamObject(builder, { { "Type", PDFObject::createName("XObject") }, { "Subtype", PDFObject::createName("Form") },
                                                               { "BBox", Documents::createIntegerArrayObject({ 0, 0, 10, 10 }) },
                                                               { "Resources", Documents::createDictionaryObject({ { "XObject", Documents::createDictionaryObject({ { "ImF", image } }) } }) } },
                                                    QByteArray("q 10 0 0 10 0 0 cm /ImF Do Q"));
        PDFDictionaryBuilder resources;
        resources.addEntry(PDFInplaceOrMemoryString("XObject"), Documents::createDictionaryObject({ { "Fm", form } }));
        return resources;
    });
    PDFContentContainerPointer page = build(formDocument, pageKey(formDocument));
    PDFContentContainerPointer form = build(formDocument, PDFContentContainerKey::createForm(Documents::findNodes(*page, PDFContentNodeKind::FormUse)[0]->getData().xobject));
    QVERIFY(form);
    const PDFContentDisplayImage formImage = PDFContentDisplay::decodeImage(&formDocument, form, Documents::findNodes(*form, PDFContentNodeKind::Image)[0]->getId(), PDFContentDisplayImageOptions(), nullptr);
    QCOMPARE(formImage.status, PDFContentDisplayImage::Status::Decoded);
    QCOMPARE(getPixel(formImage.image, 0, 0), QByteArray("0 0 0 255"));
}

void ContentDisplayTest::imageLimits()
{
    // 4 x 2 pixels: at most 2 pixels gives 2 x 1 (the scale sqrt(2 / 8) = 0.5), at most 3 pixels too
    // (floor(4 x 0.61) = 2, floor(2 x 0.61) = 1); a thin image 100 x 1 with at most 10 pixels: 10 x 1
    const QByteArray samples(4 * 2 * 3, char(0x40));
    PDFDocument document = createImageDocument("q 10 0 0 10 0 0 cm /Im0 Do Q /Im1 Do",
                                               { { { { "Width", PDFObject::createInteger(4) }, { "Height", PDFObject::createInteger(2) },
                                                     { "ColorSpace", PDFObject::createName("DeviceRGB") }, { "BitsPerComponent", PDFObject::createInteger(8) } }, samples },
                                                 { { { "Width", PDFObject::createInteger(100) }, { "Height", PDFObject::createInteger(1) },
                                                     { "ColorSpace", PDFObject::createName("DeviceGray") }, { "BitsPerComponent", PDFObject::createInteger(8) } }, QByteArray(100, char(0)) } });
    PDFContentContainerPointer container = build(document, pageKey(document));
    const std::vector<PDFContentNodePointer> images = Documents::findNodes(*container, PDFContentNodeKind::Image);
    QCOMPARE(images.size(), size_t(2));

    PDFContentDisplayImageOptions options;
    options.maximumPixels = 2;
    PDFContentDisplayImage image = PDFContentDisplay::decodeImage(&document, container, images[0]->getId(), options, nullptr);
    QCOMPARE(image.status, PDFContentDisplayImage::Status::Decoded);
    QCOMPARE(image.image.size(), QSize(2, 1));
    QCOMPARE(image.sourceSize, QSize(4, 2));
    options.maximumPixels = 3;
    QCOMPARE(PDFContentDisplay::decodeImage(&document, container, images[0]->getId(), options, nullptr).image.size(), QSize(2, 1));
    options.maximumPixels = 8;
    QCOMPARE(PDFContentDisplay::decodeImage(&document, container, images[0]->getId(), options, nullptr).image.size(), QSize(4, 2));
    options.maximumPixels = 10;
    QCOMPARE(PDFContentDisplay::decodeImage(&document, container, images[1]->getId(), options, nullptr).image.size(), QSize(10, 1));

    // /Width x /Height above 2^31 (65536 x 65536 = 2^32), and a soft mask of that size: refused
    // before any decoding (the data are 3 bytes)
    PDFDocument largeDocument = Documents::createDocument("/Im0 Do /Im1 Do", [](PDFDocumentBuilder* builder)
    {
        PDFObject largeMask = Documents::addStreamObject(builder, { { "Type", PDFObject::createName("XObject") }, { "Subtype", PDFObject::createName("Image") },
                                                                    { "Width", PDFObject::createInteger(65536) }, { "Height", PDFObject::createInteger(65536) },
                                                                    { "ColorSpace", PDFObject::createName("DeviceGray") }, { "BitsPerComponent", PDFObject::createInteger(8) } },
                                                         QByteArray("\x00", 1));
        PDFObject large = Documents::addStreamObject(builder, { { "Type", PDFObject::createName("XObject") }, { "Subtype", PDFObject::createName("Image") },
                                                                { "Width", PDFObject::createInteger(65536) }, { "Height", PDFObject::createInteger(65536) },
                                                                { "ColorSpace", PDFObject::createName("DeviceRGB") }, { "BitsPerComponent", PDFObject::createInteger(8) } },
                                                     QByteArray("\x00\x00\x00", 3));
        PDFObject masked = Documents::addStreamObject(builder, { { "Type", PDFObject::createName("XObject") }, { "Subtype", PDFObject::createName("Image") },
                                                                 { "Width", PDFObject::createInteger(1) }, { "Height", PDFObject::createInteger(1) },
                                                                 { "ColorSpace", PDFObject::createName("DeviceRGB") }, { "BitsPerComponent", PDFObject::createInteger(8) },
                                                                 { "SMask", largeMask } },
                                                      QByteArray("\x00\x00\x00", 3));
        PDFDictionaryBuilder resources;
        resources.addEntry(PDFInplaceOrMemoryString("XObject"), Documents::createDictionaryObject({ { "Im0", large }, { "Im1", masked } }));
        return resources;
    });
    PDFContentContainerPointer largeContainer = build(largeDocument, pageKey(largeDocument));
    const std::vector<PDFContentNodePointer> largeImages = Documents::findNodes(*largeContainer, PDFContentNodeKind::Image);
    QCOMPARE(largeImages.size(), size_t(2));
    const PDFContentDisplayImage large = PDFContentDisplay::decodeImage(&largeDocument, largeContainer, largeImages[0]->getId(), PDFContentDisplayImageOptions(), nullptr);
    QCOMPARE(large.status, PDFContentDisplayImage::Status::TooLarge);
    QVERIFY(large.image.isNull());
    QCOMPARE(large.sourceSize, QSize(65536, 65536));
    QCOMPARE(PDFContentDisplay::decodeImage(&largeDocument, largeContainer, largeImages[1]->getId(), PDFContentDisplayImageOptions(), nullptr).status, PDFContentDisplayImage::Status::TooLarge);
}

void ContentDisplayTest::imageRefused()
{
    PDFDocument document = Documents::createSoftMaskImageDocument();
    PDFContentContainerPointer container = build(document, pageKey(document));
    const PDFContentNodeId imageId = Documents::findNodes(*container, PDFContentNodeKind::Image)[0]->getId();

    // No image node, no document, no container
    QCOMPARE(PDFContentDisplay::decodeImage(&document, container, container->getRoot()->getId(), PDFContentDisplayImageOptions(), nullptr).status, PDFContentDisplayImage::Status::NotImage);
    QCOMPARE(PDFContentDisplay::decodeImage(nullptr, container, imageId, PDFContentDisplayImageOptions(), nullptr).status, PDFContentDisplayImage::Status::NotImage);
    QCOMPARE(PDFContentDisplay::decodeImage(&document, nullptr, imageId, PDFContentDisplayImageOptions(), nullptr).status, PDFContentDisplayImage::Status::NotImage);

    // Canceled
    CanceledControl canceled;
    const PDFContentDisplayImage canceledImage = PDFContentDisplay::decodeImage(&document, container, imageId, PDFContentDisplayImageOptions(), &canceled);
    QCOMPARE(canceledImage.status, PDFContentDisplayImage::Status::Canceled);
    QVERIFY(canceledImage.image.isNull());

    // Data, which /FlateDecode cannot read: failed with a reason
    PDFDocument brokenDocument = createImageDocument("/Im0 Do", { { { { "Width", PDFObject::createInteger(2) }, { "Height", PDFObject::createInteger(2) },
                                                                      { "ColorSpace", PDFObject::createName("DeviceRGB") }, { "BitsPerComponent", PDFObject::createInteger(8) },
                                                                      { "Filter", PDFObject::createName("FlateDecode") } }, QByteArray("not a flate stream") } });
    const PDFContentDisplayImage broken = decodeFirstImage(brokenDocument, PDFContentDisplayImageOptions(), nullptr);
    QCOMPARE(broken.status, PDFContentDisplayImage::Status::Failed);
    QVERIFY(!broken.errorText.isEmpty());
    QVERIFY(broken.image.isNull());
}

// ---------------------------------------------------------------- item 5

void ContentDisplayTest::clipChain()
{
    // q [clip 0 0 100 100 W n] [10 10 20 20 re W* f: paints and clips] [rg] [5 5 5 5 re f] Q [the line]
    //  - the red rectangle is drawn under both clips (nonzero, then even-odd);
    //  - the path, which paints and clips, under the first one only (W applies after its painting);
    //  - the line after Q under none (Q restores the clip)
    PDFDocument document = Documents::createDocument("q 0 0 100 100 re W n 10 10 20 20 re W* f 1 0 0 rg 5 5 5 5 re f Q 50 50 m 60 60 l S", &Documents::createNoResources);
    PDFContentContainerPointer container = build(document, pageKey(document));
    const std::vector<PDFContentNodePointer> paths = Documents::findNodes(*container, PDFContentNodeKind::Path);
    QCOMPARE(paths.size(), size_t(4));

    const PDFContentDisplayClipChain red = PDFContentDisplay::getClipChain(*container, paths[2]->getId());
    QVERIFY(red.isValid);
    QVERIFY(!red.isUnknown);
    QCOMPARE(red.clips.size(), size_t(2));
    QCOMPARE(red.clips[0].node, paths[0]->getId());
    QCOMPARE(red.clips[0].fillRule, Qt::WindingFill);
    QVERIFY(isClose(red.clips[0].path.getBoundingBox(), QRectF(0, 0, 100, 100), 1e-9));
    QCOMPARE(red.clips[1].node, paths[1]->getId());
    QCOMPARE(red.clips[1].fillRule, Qt::OddEvenFill);
    QVERIFY(!red.clips[1].isText);

    const PDFContentDisplayClipChain paintAndClip = PDFContentDisplay::getClipChain(*container, paths[1]->getId());
    QCOMPARE(paintAndClip.clips.size(), size_t(1));
    QCOMPARE(paintAndClip.clips[0].node, paths[0]->getId());

    QVERIFY(PDFContentDisplay::getClipChain(*container, paths[3]->getId()).clips.empty());
    QVERIFY(!PDFContentDisplay::getClipChain(*container, PDFContentNodeId{ 999 }).isValid);

    // An override of the clip moves its path into the default space: [1 0 0 1 5 0]
    PDFContentStateOverride override;
    override.transform = QTransform(1, 0, 0, 1, 5, 0);
    PDFContentContainerPointer changed = withOverride(container, paths[0]->getId(), override);
    QVERIFY(isClose(PDFContentDisplay::getClipChain(*changed, paths[2]->getId()).clips[0].path.getBoundingBox(), QRectF(5, 0, 100, 100), 1e-9));

    // An unknown operator before the node may have changed the clip
    PDFDocument opaqueDocument = Documents::createDocument("1 2 xyz 0 0 10 10 re f", &Documents::createNoResources);
    PDFContentContainerPointer opaque = build(opaqueDocument, pageKey(opaqueDocument));
    QVERIFY(PDFContentDisplay::getClipChain(*opaque, Documents::findNodes(*opaque, PDFContentNodeKind::Path)[0]->getId()).isUnknown);
}

void ContentDisplayTest::clipChainMarkedContentAndText()
{
    // A marked content does not restore the state: the clip inside of it reaches the line after EMC;
    // a clipping text object clips the rectangle after its ET
    PDFDocument document = Documents::createFontsDocument("/P BMC 0 0 50 50 re W n EMC 1 1 m 2 2 l S BT /F1 10 Tf 7 Tr (A) Tj ET 0 0 10 10 re f");
    PDFContentContainerPointer container = build(document, pageKey(document));
    const std::vector<PDFContentNodePointer> paths = Documents::findNodes(*container, PDFContentNodeKind::Path);
    QCOMPARE(paths.size(), size_t(3));
    const PDFContentNodeId textId = Documents::findNodes(*container, PDFContentNodeKind::TextObject)[0]->getId();

    const PDFContentDisplayClipChain line = PDFContentDisplay::getClipChain(*container, paths[1]->getId());
    QCOMPARE(line.clips.size(), size_t(1));
    QCOMPARE(line.clips[0].node, paths[0]->getId());

    const PDFContentDisplayClipChain rectangle = PDFContentDisplay::getClipChain(*container, paths[2]->getId());
    QCOMPARE(rectangle.clips.size(), size_t(2));
    QCOMPARE(rectangle.clips[1].node, textId);
    QVERIFY(rectangle.clips[1].isText);
    QVERIFY(rectangle.clips[1].path.isEmpty());

    // Inside of a text object a clip by text of an earlier show is not in effect yet (it is at ET)
    PDFDocument textDocument = Documents::createFontsDocument("BT /F1 10 Tf 7 Tr (A) Tj 0 Tr (B) Tj ET");
    PDFContentContainerPointer textContainer = build(textDocument, pageKey(textDocument));
    QVERIFY(PDFContentDisplay::getClipChain(*textContainer, Documents::findNodes(*textContainer, PDFContentNodeKind::TextShow)[1]->getId()).clips.empty());
}

void ContentDisplayTest::clippedNodes()
{
    PDFDocument document = Documents::createDocument("q 0 0 100 100 re W n 10 10 20 20 re W* f 1 0 0 rg 5 5 5 5 re f Q 50 50 m 60 60 l S", &Documents::createNoResources);
    PDFContentContainerPointer container = build(document, pageKey(document));
    const std::vector<PDFContentNodePointer> paths = Documents::findNodes(*container, PDFContentNodeKind::Path);
    const PDFContentNodePointer group = Documents::findNodes(*container, PDFContentNodeKind::Group)[0];

    // The siblings after the clip up to Q: the path, the state run, the red rectangle
    const std::vector<PDFContentNodeId> clipped = PDFContentDisplay::getClippedNodes(*container, paths[0]->getId());
    std::vector<PDFContentNodeId> expected;
    for (size_t i = 1; i < group->getChildren().size(); ++i)
    {
        expected.push_back(group->getChildren()[i]->getId());
    }
    QCOMPARE(expected.size(), size_t(3));
    QCOMPARE(clipped, expected);

    // A node without a clip effect, an unknown node
    QVERIFY(PDFContentDisplay::getClippedNodes(*container, paths[2]->getId()).empty());
    QVERIFY(PDFContentDisplay::getClippedNodes(*container, PDFContentNodeId{ 999 }).empty());

    // Through the end of a marked content up to the end of the content; a clipping text show clips
    // after the end of its text object
    PDFDocument markedDocument = Documents::createFontsDocument("/P BMC 0 0 50 50 re W n EMC 1 1 m 2 2 l S BT /F1 10 Tf 7 Tr (A) Tj ET 0 0 10 10 re f");
    PDFContentContainerPointer marked = build(markedDocument, pageKey(markedDocument));
    const std::vector<PDFContentNodePointer> markedPaths = Documents::findNodes(*marked, PDFContentNodeKind::Path);
    const PDFContentNodeId textId = Documents::findNodes(*marked, PDFContentNodeKind::TextObject)[0]->getId();
    const std::vector<PDFContentNodeId> markedClipped = PDFContentDisplay::getClippedNodes(*marked, markedPaths[0]->getId());
    QCOMPARE(markedClipped, (std::vector<PDFContentNodeId>{ markedPaths[1]->getId(), textId, markedPaths[2]->getId() }));
    const std::vector<PDFContentNodeId> textClipped = PDFContentDisplay::getClippedNodes(*marked, Documents::findNodes(*marked, PDFContentNodeKind::TextShow)[0]->getId());
    QCOMPARE(textClipped, (std::vector<PDFContentNodeId>{ markedPaths[2]->getId() }));
}

// ---------------------------------------------------------------- item 6

void ContentDisplayTest::counts()
{
    // Two paths: "re" is m, three l, h (5 segments, PDFContentPath::addRectangle), "m l c" 3 segments;
    // two glyphs; one image
    PDFDocument document = Documents::createFontsDocument("0 0 10 10 re f 0 0 m 10 10 l 20 0 30 0 40 10 c S BT /F1 10 Tf (AB) Tj ET");
    PDFContentContainerPointer container = build(document, pageKey(document));
    const PDFContentDisplayCounts counts = PDFContentDisplay::getCounts(*container);
    QCOMPARE(counts.pathCount, size_t(2));
    QCOMPARE(counts.pathSegmentCount, size_t(8));
    QCOMPARE(counts.glyphCount, size_t(2));
    QCOMPARE(counts.imageCount, size_t(0));
    QCOMPARE(counts.nodeCount, container->getNodeCount());

    // The same version again; another version has its own counts
    QCOMPARE(PDFContentDisplay::getCounts(*container).pathSegmentCount, size_t(8));
    PDFContentContainerEditor editor(container);
    QVERIFY(editor.removeNode(Documents::findNodes(*container, PDFContentNodeKind::Path)[0]->getId()));
    PDFContentContainerPointer changed = editor.build();
    QVERIFY(changed->getVersion() != container->getVersion());
    QCOMPARE(PDFContentDisplay::getCounts(*changed).pathSegmentCount, size_t(3));
    QCOMPARE(PDFContentDisplay::getCounts(*changed).pathCount, size_t(1));
    QCOMPARE(PDFContentDisplay::getCounts(*container).pathSegmentCount, size_t(8));

    PDFDocument imageDocument = Documents::createSoftMaskImageDocument();
    PDFContentContainerPointer imageContainer = build(imageDocument, pageKey(imageDocument));
    QCOMPARE(PDFContentDisplay::getCounts(*imageContainer).imageCount, size_t(1));
}

// ---------------------------------------------------------------- item 7

void ContentDisplayTest::shadingGradients()
{
    PDFDocument document = createShadingDocument("/Sh2 sh /Sh3 sh /Sh4 sh /Pattern cs /PS scn 0 0 10 10 re f");
    PDFContentContainerPointer container = build(document, pageKey(document));
    const std::vector<PDFContentNodePointer> shadings = Documents::findNodes(*container, PDFContentNodeKind::Shading);
    const std::vector<PDFContentNodePointer> paths = Documents::findNodes(*container, PDFContentNodeKind::Path);
    QCOMPARE(shadings.size(), size_t(3));
    QCOMPARE(paths.size(), size_t(1));

    // /Sh2: axial (0 0) - (100 0), no extension; the function C0 + t (C1 - C0) (ISO 32000-2, 7.10.3,
    // N = 1) sampled at 256 points: the stop 51 is at t = 51 / 255 = 0.2, the color 0.8 0 0.2
    const PDFContentDisplayShading axial = PDFContentDisplay::getShading(&document, container, shadings[0]->getId(), false, PDFContentDisplayImageOptions(), nullptr);
    QCOMPARE(axial.status, PDFContentDisplayShading::Status::Done);
    QCOMPARE(axial.kind, PDFContentDisplayShading::Kind::Axial);
    QVERIFY(isClose(axial.start, QPointF(0, 0)));
    QVERIFY(isClose(axial.end, QPointF(100, 0)));
    QVERIFY(!axial.extendStart && !axial.extendEnd);
    QVERIFY(axial.matrix.isIdentity());
    QCOMPARE(axial.stops.size(), size_t(PDFContentDisplay::MAXIMUM_GRADIENT_STOPS));
    QCOMPARE(axial.stops[0].position, 0.0);
    QCOMPARE(axial.stops[255].position, 1.0);
    QVERIFY(isRgb(axial.stops[0].color, 255, 0, 0));
    QVERIFY(isRgb(axial.stops[255].color, 0, 0, 255));
    QVERIFY(std::abs(axial.stops[51].position - 0.2) <= 1e-12);
    QVERIFY(isRgb(axial.stops[51].color, 204, 0, 51));
    QVERIFY(!axial.backgroundColor.isValid());

    // /Sh3: radial, the circles (10 10) r 0 and r 50, extended at the start; DeviceGray 0 ... 1
    const PDFContentDisplayShading radial = PDFContentDisplay::getShading(&document, container, shadings[1]->getId(), false, PDFContentDisplayImageOptions(), nullptr);
    QCOMPARE(radial.status, PDFContentDisplayShading::Status::Done);
    QCOMPARE(radial.kind, PDFContentDisplayShading::Kind::Radial);
    QVERIFY(isClose(radial.start, QPointF(10, 10)));
    QVERIFY(isClose(radial.end, QPointF(10, 10)));
    QCOMPARE(radial.startRadius, 0.0);
    QCOMPARE(radial.endRadius, 50.0);
    QVERIFY(radial.extendStart && !radial.extendEnd);
    QVERIFY(isRgb(radial.stops[0].color, 0, 0, 0));
    QVERIFY(isRgb(radial.stops[255].color, 255, 255, 255));

    // /Sh4: function based - a picture since the fix package FX1 (the expected colors of every
    // type of a picture: meshShadings); without /BBox and a clip its rectangle is the media box
    PDFContentDisplayImageOptions pictureOptions;
    pictureOptions.maximumPixels = 400;
    const PDFContentDisplayShading functionBased = PDFContentDisplay::getShading(&document, container, shadings[2]->getId(), false, pictureOptions, nullptr);
    QCOMPARE(functionBased.status, PDFContentDisplayShading::Status::Done);
    QCOMPARE(functionBased.kind, PDFContentDisplayShading::Kind::Picture);
    QVERIFY(isClose(functionBased.pictureRectangle, QRectF(0, 0, Documents::PAGE_SIZE, Documents::PAGE_SIZE), 1e-9));
    QCOMPARE(functionBased.picture.size(), QSize(20, 20));

    // The shading pattern /PS fills the rectangle: the pattern space under /Matrix [1 0 0 1 5 5]
    const PDFContentDisplayShading pattern = PDFContentDisplay::getShading(&document, container, paths[0]->getId(), false, PDFContentDisplayImageOptions(), nullptr);
    QCOMPARE(pattern.status, PDFContentDisplayShading::Status::Done);
    QCOMPARE(pattern.kind, PDFContentDisplayShading::Kind::Axial);
    QVERIFY(isClose(pattern.matrix, QTransform(1, 0, 0, 1, 5, 5)));

    // The stroke is no pattern; no document; canceled
    QCOMPARE(PDFContentDisplay::getShading(&document, container, paths[0]->getId(), true, PDFContentDisplayImageOptions(), nullptr).status, PDFContentDisplayShading::Status::NotShading);
    QCOMPARE(PDFContentDisplay::getShading(nullptr, container, shadings[0]->getId(), false, PDFContentDisplayImageOptions(), nullptr).status, PDFContentDisplayShading::Status::NotShading);
    CanceledControl canceled;
    QCOMPARE(PDFContentDisplay::getShading(&document, container, shadings[0]->getId(), false, PDFContentDisplayImageOptions(), &canceled).status, PDFContentDisplayShading::Status::Canceled);

    // A shading node is no tiling pattern
    QCOMPARE(PDFContentDisplay::getTilingCell(&document, container, paths[0]->getId(), false, PDFContentDisplayImageOptions(), nullptr).status, PDFContentDisplayTilingCell::Status::NotTilingPattern);
}

void ContentDisplayTest::tilingCell()
{
    // createTwoTilingPatternsDocument: the first path fills with /PU (uncolored, the cell "0 0 6 6 re
    // f", /Matrix [1 0 0 1 3 3]) in 0 0.5 0; the second one fills with /PC (colored: red [0 0 5 5],
    // blue [5 5 5 5]); the third one strokes with /PU in red. /BBox [0 0 10 10], the steps 10.
    PDFDocument document = Documents::createTwoTilingPatternsDocument();
    PDFContentContainerPointer container = build(document, pageKey(document));
    const std::vector<PDFContentNodePointer> paths = Documents::findNodes(*container, PDFContentNodeKind::Path);

    // 100 pixels: 10 x 10, one pixel per unit; the pattern y goes up, the rows of the picture down:
    // red covers the columns 0 ... 4 of the rows 5 ... 9, blue the columns 5 ... 9 of the rows 0 ... 4
    PDFContentDisplayImageOptions options;
    options.maximumPixels = 100;
    const PDFContentDisplayTilingCell colored = PDFContentDisplay::getTilingCell(&document, container, paths[1]->getId(), false, options, nullptr);
    QCOMPARE(colored.status, PDFContentDisplayTilingCell::Status::Done);
    QCOMPARE(colored.picture.size(), QSize(10, 10));
    QVERIFY(isClose(colored.cellRectangle, QRectF(0, 0, 10, 10), 1e-9));
    QCOMPARE(colored.xStep, 10.0);
    QCOMPARE(colored.yStep, 10.0);
    QVERIFY(colored.matrix.isIdentity());
    QCOMPARE(getPixel(colored.picture, 2, 7), QByteArray("255 0 0 255"));
    QCOMPARE(getPixel(colored.picture, 7, 2), QByteArray("0 0 255 255"));
    QCOMPARE(colored.picture.pixelColor(7, 7).alpha(), 0);
    QCOMPARE(colored.picture.pixelColor(2, 2).alpha(), 0);

    // 400 pixels: 20 x 20; the point (2.5 2.5) of the pattern is the pixel (5 15)
    options.maximumPixels = 400;
    const PDFContentDisplayTilingCell larger = PDFContentDisplay::getTilingCell(&document, container, paths[1]->getId(), false, options, nullptr);
    QCOMPARE(larger.picture.size(), QSize(20, 20));
    QCOMPARE(getPixel(larger.picture, 5, 15), QByteArray("255 0 0 255"));

    // The uncolored /PU in the color of the use: 0 0.5 0 for the fill, red for the stroke; the square
    // [0 0 6 6] covers the columns 0 ... 5 of the rows 4 ... 9
    options.maximumPixels = 100;
    const PDFContentDisplayTilingCell uncolored = PDFContentDisplay::getTilingCell(&document, container, paths[0]->getId(), false, options, nullptr);
    QCOMPARE(uncolored.status, PDFContentDisplayTilingCell::Status::Done);
    QVERIFY(isClose(uncolored.matrix, QTransform(1, 0, 0, 1, 3, 3)));
    QVERIFY(isRgb(uncolored.picture.pixelColor(2, 7), 0, 128, 0));
    QCOMPARE(uncolored.picture.pixelColor(8, 2).alpha(), 0);
    const PDFContentDisplayTilingCell stroke = PDFContentDisplay::getTilingCell(&document, container, paths[2]->getId(), true, options, nullptr);
    QCOMPARE(stroke.status, PDFContentDisplayTilingCell::Status::Done);
    QCOMPARE(getPixel(stroke.picture, 2, 7), QByteArray("255 0 0 255"));

    // A tiling pattern is no shading; canceled
    QCOMPARE(PDFContentDisplay::getShading(&document, container, paths[1]->getId(), false, options, nullptr).status, PDFContentDisplayShading::Status::NotShading);
    CanceledControl canceled;
    const PDFContentDisplayTilingCell canceledCell = PDFContentDisplay::getTilingCell(&document, container, paths[1]->getId(), false, options, &canceled);
    QCOMPARE(canceledCell.status, PDFContentDisplayTilingCell::Status::Canceled);
    QVERIFY(canceledCell.picture.isNull());
}

// ---------------------------------------------------------------- fix package FX1 of stage E1

PDFDocument ContentDisplayTest::createMeshDocument(const QByteArray& content)
{
    return Documents::createDocument(content, [](PDFDocumentBuilder* builder)
    {
        // The vertices and the patches in the units of the page: the coordinates are written with
        // /Decode [0 2^n - 1] (8 or 16 bits), so a value is its coordinate; the colors of 8 bits
        // with /Decode [0 1], DeviceRGB (ISO 32000-2, 8.7.4.5.5 - 8.7.4.5.8)
        auto meshEntries = [](int shadingType, int bitsPerCoordinate, bool hasFlag)
        {
            const int coordinateMaximum = (1 << bitsPerCoordinate) - 1;
            Documents::DictionaryEntries entries = { { "ShadingType", PDFObject::createInteger(shadingType) },
                                                     { "ColorSpace", PDFObject::createName("DeviceRGB") },
                                                     { "BitsPerCoordinate", PDFObject::createInteger(bitsPerCoordinate) },
                                                     { "BitsPerComponent", PDFObject::createInteger(8) },
                                                     { "Decode", Documents::createIntegerArrayObject({ 0, coordinateMaximum, 0, coordinateMaximum, 0, 1, 0, 1, 0, 1 }) } };
            if (hasFlag)
            {
                entries.emplace_back("BitsPerFlag", PDFObject::createInteger(8));
            }
            return entries;
        };

        auto byte = [](int value) { return char(value & 0xFF); };
        auto word = [&byte](int value) { return bytes({ byte(value >> 8), byte(value) }); };

        // /S1: type 1 over the domain [0 1 0 1] mapped by /Matrix [100 0 0 100 0 0] onto the square
        // 0 ... 100; the function { 0 } of the type 4 gives (x, y, 0): red = x / 100, green = y / 100
        PDFObject function = Documents::addStreamObject(builder, { { "FunctionType", PDFObject::createInteger(4) },
                                                                   { "Domain", Documents::createIntegerArrayObject({ 0, 1, 0, 1 }) },
                                                                   { "Range", Documents::createIntegerArrayObject({ 0, 1, 0, 1, 0, 1 }) } }, QByteArray("{ 0 }"));
        PDFObject functionShading = Documents::createDictionaryObject({ { "ShadingType", PDFObject::createInteger(1) },
                                                                        { "ColorSpace", PDFObject::createName("DeviceRGB") },
                                                                        { "Matrix", Documents::createIntegerArrayObject({ 100, 0, 0, 100, 0, 0 }) },
                                                                        { "Function", function } });

        // /S4: one free-form triangle (flag 0): (0 0) red, (100 0) green, (0 100) blue
        QByteArray freeForm;
        freeForm += bytes({ byte(0), byte(0), byte(0), byte(255), byte(0), byte(0) });
        freeForm += bytes({ byte(0), byte(100), byte(0), byte(0), byte(255), byte(0) });
        freeForm += bytes({ byte(0), byte(0), byte(100), byte(0), byte(0), byte(255) });
        PDFObject freeFormShading = Documents::addStreamObject(builder, meshEntries(4, 8, true), freeForm);

        // /S5: a lattice of 2 x 2 vertices: (0 0) red, (100 0) green; (0 100) blue, (100 100) white
        Documents::DictionaryEntries latticeEntries = meshEntries(5, 8, false);
        latticeEntries.emplace_back("VerticesPerRow", PDFObject::createInteger(2));
        QByteArray lattice;
        lattice += bytes({ byte(0), byte(0), byte(255), byte(0), byte(0) });
        lattice += bytes({ byte(100), byte(0), byte(0), byte(255), byte(0) });
        lattice += bytes({ byte(0), byte(100), byte(0), byte(0), byte(255) });
        lattice += bytes({ byte(100), byte(100), byte(255), byte(255), byte(255) });
        PDFObject latticeShading = Documents::addStreamObject(builder, latticeEntries, lattice);

        // /S6, /S7: one patch over the square 0 ... 99 with straight edges and the control points at
        // the thirds (so the patch maps (u, v) linearly: x = 99 u, y = 99 v); the colors of the
        // corners (u v) = (0 0) black, (0 1) green, (1 1) yellow, (1 0) red: the color (u, v, 0)
        auto point = [&word](int x, int y) { return word(x) + word(y); };
        QByteArray coons(1, byte(0));
        for (const auto& corner : { std::pair(0, 0), std::pair(0, 33), std::pair(0, 66), std::pair(0, 99), std::pair(33, 99), std::pair(66, 99),
                                    std::pair(99, 99), std::pair(99, 66), std::pair(99, 33), std::pair(99, 0), std::pair(66, 0), std::pair(33, 0) })
        {
            coons += point(corner.first, corner.second);
        }
        QByteArray tensor = coons;
        for (const auto& inner : { std::pair(33, 33), std::pair(33, 66), std::pair(66, 66), std::pair(66, 33) })
        {
            tensor += point(inner.first, inner.second);
        }
        const QByteArray colors = bytes({ byte(0), byte(0), byte(0), byte(0), byte(255), byte(0), byte(255), byte(255), byte(0), byte(255), byte(0), byte(0) });
        PDFObject coonsShading = Documents::addStreamObject(builder, meshEntries(6, 16, true), coons + colors);
        PDFObject tensorShading = Documents::addStreamObject(builder, meshEntries(7, 16, true), tensor + colors);

        // The limit of 200 000 triangles (PDFContentDisplay::MAXIMUM_MESH_TRIANGLES), counted from
        // the sizes of the data: /L4 200 003 vertices of 6 bytes (200 001 triangles), /L4E 200 002
        // (200 000 triangles: within the limit; the flag 0, then the flag 1 - every vertex makes a
        // triangle with the two before it, 8.7.4.5.5); /L5 a lattice of 2 x 100 002 vertices of 5
        // bytes (2 x 100 001 x 1 = 200 002 triangles); /L6 Coons of 8-bit coordinates, 2 300 023
        // bytes: at most 18 400 184 / 184 = 100 001 patches of the least size (a flag, 8 points, 2
        // colors: 8 + 128 + 48 bits), two triangles each
        PDFObject large4 = Documents::addStreamObject(builder, meshEntries(4, 8, true), QByteArray(200003 * 6, char(0)));
        QByteArray edgeData(200002 * 6, char(0));
        for (qsizetype i = 6; i < edgeData.size(); i += 6)
        {
            edgeData[i] = char(1);
        }
        PDFObject large4Edge = Documents::addStreamObject(builder, meshEntries(4, 8, true), edgeData);
        Documents::DictionaryEntries large5Entries = meshEntries(5, 8, false);
        large5Entries.emplace_back("VerticesPerRow", PDFObject::createInteger(2));
        PDFObject large5 = Documents::addStreamObject(builder, large5Entries, QByteArray(2 * 100002 * 5, char(0)));
        PDFObject large6 = Documents::addStreamObject(builder, meshEntries(6, 8, true), QByteArray(2300023, char(0)));

        // Over the limit by the subdivision (the data are within it): /L4S 30 triangles of the data,
        // each one a half of the square 0 ... 100 with the colors red, green, blue at its corners
        // (the flag 0, then the flag 1: each vertex a triangle with the two before it; the vertices
        // go round the four corners, the colors round the three), subdivided down to one pixel -
        // about 20 000 triangles each; /L6S eight patches of /S6, each subdivided until the colors of
        // the corners of a triangle differ by 1 % (the legs 99 / 2^7): 2 x 4^7 = 32 768 triangles
        // each, 262 144 together
        QByteArray subdivided;
        const std::pair<int, int> corners[] = { { 0, 0 }, { 100, 0 }, { 0, 100 }, { 100, 100 } };
        const QByteArray rgb[] = { bytes({ 255, 0, 0 }), bytes({ 0, 255, 0 }), bytes({ 0, 0, 255 }) };
        for (int i = 0; i < 32; ++i)
        {
            const std::pair<int, int>& corner = corners[i % 4];
            subdivided += bytes({ i < 3 ? 0 : 1, corner.first, corner.second }) + rgb[i % 3];
        }
        PDFObject subdividedShading = Documents::addStreamObject(builder, meshEntries(4, 8, true), subdivided);
        PDFObject subdividedPatches = Documents::addStreamObject(builder, meshEntries(6, 16, true), (coons + colors).repeated(8));

        // /PM: a shading pattern of the triangle of /S4 with /Background [1 1 1] (8.7.4.3: the
        // background fills what the shading does not paint, when it is used as a pattern)
        Documents::DictionaryEntries backgroundEntries = meshEntries(4, 8, true);
        backgroundEntries.emplace_back("Background", Documents::createIntegerArrayObject({ 1, 1, 1 }));
        PDFObject backgroundShading = Documents::addStreamObject(builder, backgroundEntries, freeForm);
        PDFObject pattern = Documents::createDictionaryObject({ { "PatternType", PDFObject::createInteger(2) }, { "Shading", backgroundShading } });

        PDFDictionaryBuilder resources;
        resources.addEntry(PDFInplaceOrMemoryString("Shading"), Documents::createDictionaryObject({ { "S1", functionShading }, { "S4", freeFormShading }, { "S5", latticeShading },
                                                                                                    { "S6", coonsShading }, { "S7", tensorShading }, { "L4", large4 },
                                                                                                    { "L4E", large4Edge }, { "L5", large5 }, { "L6", large6 },
                                                                                                    { "L4S", subdividedShading }, { "L6S", subdividedPatches } }));
        resources.addEntry(PDFInplaceOrMemoryString("Pattern"), Documents::createDictionaryObject({ { "PM", pattern } }));
        return resources;
    });
}

QByteArray ContentDisplayTest::createGrayJpeg(int sample, int width, int height, bool withEndMarker)
{
    auto word = [](int value) { return bytes({ char((value >> 8) & 0xFF), char(value & 0xFF) }); };

    QByteArray data("\xFF\xD8", 2);

    // DQT (B.2.4.1): table 0, all values 8
    data += QByteArray("\xFF\xDB", 2) + word(67) + QByteArray(1, char(0)) + QByteArray(64, char(8));

    // DHT (B.2.4.2): the luminance DC table of Annex K (Table K.3) and an AC table of the end of
    // block alone (the code 0)
    data += QByteArray("\xFF\xC4", 2) + word(2 + 17 + 12 + 17 + 1);
    data += QByteArray(1, char(0x00));
    for (const int count : { 0, 1, 5, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0 })
    {
        data += char(count);
    }
    for (int value = 0; value < 12; ++value)
    {
        data += char(value);
    }
    data += char(0x10);
    data += char(1);
    data += QByteArray(15, char(0));
    data += char(0x00);

    // SOF0 (B.2.2): 8 bits, Y, X, one component (H = V = 1, table 0)
    data += QByteArray("\xFF\xC0", 2) + word(11) + QByteArray(1, char(8)) + word(height) + word(width) + bytes({ char(1), char(1), char(0x11), char(0) });

    // SOS (B.2.3): the component, the tables 0 / 0, Ss 0, Se 63, Ah = Al = 0
    data += QByteArray("\xFF\xDA", 2) + word(8) + bytes({ char(1), char(1), char(0), char(0), char(0x3F), char(0) });

    // The block: the DC difference 192 - 128 = 64 is of the category 7 (the code 11110 of Table
    // K.3), its 7 additional bits 1000000, the end of block 0, padded by 1 bits (F.1.2.3):
    // 11110100 00000111 = F4 07. Other samples are not needed by the tests.
    Q_ASSERT(sample == 192);
    Q_UNUSED(sample);
    data += bytes({ 0xF4, 0x07 });

    if (withEndMarker)
    {
        data += QByteArray("\xFF\xD9", 2);
    }
    return data;
}

QByteArray ContentDisplayTest::createJpeg2000Codestream(quint32 width, quint32 height)
{
    auto number = [](quint64 value, int byteCount)
    {
        QByteArray result;
        for (int i = byteCount - 1; i >= 0; --i)
        {
            result += char((value >> (8 * i)) & 0xFF);
        }
        return result;
    };

    // SOC, SIZ: Lsiz 41, Rsiz 0, Xsiz, Ysiz, XOsiz 0, YOsiz 0, XTsiz, YTsiz, XTOsiz 0, YTOsiz 0,
    // Csiz 1, Ssiz 7 (8 bits), XRsiz 1, YRsiz 1 (Table A.9)
    return QByteArray("\xFF\x4F\xFF\x51", 4) + number(41, 2) + number(0, 2) + number(width, 4) + number(height, 4) + number(0, 4) + number(0, 4) +
           number(width, 4) + number(height, 4) + number(0, 4) + number(0, 4) + number(1, 2) + bytes({ char(7), char(1), char(1) });
}

QByteArray ContentDisplayTest::bytes(std::initializer_list<int> values)
{
    QByteArray result;
    for (const int value : values)
    {
        result.append(char(value & 0xFF));
    }
    return result;
}

bool ContentDisplayTest::isPixelNear(const QImage& image, int x, int y, int red, int green, int blue, int tolerance)
{
    const QColor color = image.pixelColor(x, y);
    const bool result = std::abs(color.red() - red) <= tolerance && std::abs(color.green() - green) <= tolerance && std::abs(color.blue() - blue) <= tolerance && color.alpha() == 255;
    if (!result)
    {
        qWarning() << "pixel" << x << y << color << "expected" << red << green << blue;
    }
    return result;
}

void ContentDisplayTest::meshShadings()
{
    // Every shading is drawn under the clip of the square 0 ... 100: the box of sh is the clip
    // (getBoundingBox), the picture of 10 000 pixels is 100 x 100, one pixel per unit; the pixel
    // (px, py) is the point (px + 0.5, 100 - py - 0.5) of the page. The expected colors are those
    // of the definitions, the meshing approximates them within its tolerance (1 % of a component)
    // and the flat triangles of its resolution: 4 of 255 are allowed.
    PDFDocument document = createMeshDocument("q 0 0 100 100 re W n /S1 sh Q q 0 0 100 100 re W n /S4 sh Q q 0 0 100 100 re W n /S5 sh Q "
                                              "q 0 0 100 100 re W n /S6 sh Q q 0 0 100 100 re W n /S7 sh Q");
    PDFContentContainerPointer container = build(document, pageKey(document));
    const std::vector<PDFContentNodePointer> shadings = Documents::findNodes(*container, PDFContentNodeKind::Shading);
    QCOMPARE(shadings.size(), size_t(5));

    PDFContentDisplayImageOptions options;
    options.maximumPixels = 10000;
    std::vector<PDFContentDisplayShading> results;
    for (const PDFContentNodePointer& shading : shadings)
    {
        results.push_back(PDFContentDisplay::getShading(&document, container, shading->getId(), false, options, nullptr));
        const PDFContentDisplayShading& result = results.back();
        QCOMPARE(result.status, PDFContentDisplayShading::Status::Done);
        QCOMPARE(result.kind, PDFContentDisplayShading::Kind::Picture);
        QCOMPARE(result.picture.size(), QSize(100, 100));
        QVERIFY(isClose(result.pictureRectangle, QRectF(0, 0, 100, 100), 1e-9));
    }

    // Type 1 (8.7.4.5.2): the function at the point - (24.5 74.5): (0.245, 0.745, 0)
    QVERIFY(isPixelNear(results[0].picture, 24, 25, 62, 190, 0, 4));
    QVERIFY(isPixelNear(results[0].picture, 79, 89, 202, 27, 0, 4));

    // Type 4 (8.7.4.5.5): Gouraud by the barycentric coordinates - (19.5 20.5): 0.6 red, 0.195
    // green, 0.205 blue; outside of the triangle (80.5 80.5) nothing is painted
    QVERIFY(isPixelNear(results[1].picture, 19, 79, 153, 50, 52, 4));
    QCOMPARE(results[1].picture.pixelColor(80, 19).alpha(), 0);

    // Type 5 (8.7.4.5.6): the cells split into (v0 v1 v3) and (v3 v2 v0) - (74.5 25.5) in the first:
    // 0.255 red + 0.49 green + 0.255 white = (0.51, 0.745, 0.255); (24.5 75.5) in the second: 0.245
    // white + 0.51 blue + 0.245 red = (0.49, 0.245, 0.755)
    QVERIFY(isPixelNear(results[2].picture, 74, 74, 130, 190, 65, 4));
    QVERIFY(isPixelNear(results[2].picture, 24, 24, 125, 62, 193, 4));

    // Types 6, 7 (8.7.4.5.7, 8.7.4.5.8): the color bilinear in (u, v) - (24.5 25.5): u = 0.2475, v =
    // 0.2576; (74.5 75.5): u = 0.7525, v = 0.7626
    for (size_t i : { size_t(3), size_t(4) })
    {
        QVERIFY(isPixelNear(results[i].picture, 24, 74, 63, 66, 0, 4));
        QVERIFY(isPixelNear(results[i].picture, 74, 24, 192, 194, 0, 4));
    }

    // The rectangle of the picture is the box of the node within the box of the container: a clip
    // of -50 ... 350 on the page 0 ... 200 gives the page
    PDFDocument wideDocument = createMeshDocument("q -50 -50 400 400 re W n /S4 sh Q /Pattern cs /PM scn 0 0 100 100 re f");
    PDFContentContainerPointer wide = build(wideDocument, pageKey(wideDocument));
    const PDFContentDisplayShading wideShading = PDFContentDisplay::getShading(&wideDocument, wide, Documents::findNodes(*wide, PDFContentNodeKind::Shading)[0]->getId(), false, options, nullptr);
    QCOMPARE(wideShading.status, PDFContentDisplayShading::Status::Done);
    QVERIFY(isClose(wideShading.pictureRectangle, QRectF(0, 0, Documents::PAGE_SIZE, Documents::PAGE_SIZE), 1e-9));

    // A shading pattern with /Background fills the square of the path: the triangle as /S4, the rest
    // of the picture white (ISO 32000-2, 8.7.4.3); the color is given beside the picture too
    const PDFContentDisplayShading background = PDFContentDisplay::getShading(&wideDocument, wide, Documents::findNodes(*wide, PDFContentNodeKind::Path)[1]->getId(), false, options, nullptr);
    QCOMPARE(background.status, PDFContentDisplayShading::Status::Done);
    QCOMPARE(background.kind, PDFContentDisplayShading::Kind::Picture);
    QVERIFY(isClose(background.pictureRectangle, QRectF(0, 0, 100, 100), 1e-9));
    QVERIFY(isRgb(background.backgroundColor, 255, 255, 255));
    QVERIFY(isPixelNear(background.picture, 19, 79, 153, 50, 52, 4));
    QVERIFY(isPixelNear(background.picture, 80, 19, 255, 255, 255, 0));
}

void ContentDisplayTest::meshLimitAndCancel()
{
    PDFDocument document = createMeshDocument("q 0 0 100 100 re W n /L4 sh Q q 0 0 100 100 re W n /L4E sh Q q 0 0 100 100 re W n /L5 sh Q "
                                              "q 0 0 100 100 re W n /L6 sh Q q 0 0 100 100 re W n /S4 sh Q");
    PDFContentContainerPointer container = build(document, pageKey(document));
    const std::vector<PDFContentNodePointer> shadings = Documents::findNodes(*container, PDFContentNodeKind::Shading);
    QCOMPARE(shadings.size(), size_t(5));

    PDFContentDisplayImageOptions options;
    options.maximumPixels = 10000;

    // Above MAXIMUM_MESH_TRIANGLES by the sizes of the data: refused before the mesh is made - the
    // operation control is asked twice only (after the pattern, after the meshing), never by the
    // meshing, which asks it every 1024 triangles of the data and for every triangle of a patch
    for (size_t i : { size_t(0), size_t(2), size_t(3) })
    {
        CountingControl never(1000000);
        const PDFContentDisplayShading refused = PDFContentDisplay::getShading(&document, container, shadings[i]->getId(), false, options, &never);
        QCOMPARE(refused.status, PDFContentDisplayShading::Status::TooLarge);
        QCOMPARE(refused.kind, PDFContentDisplayShading::Kind::Picture);
        QVERIFY(refused.picture.isNull());
        QCOMPARE(never.getCount(), 2);
    }

    // Within the limit by the data, over it by the subdivision: refused while it is meshed
    PDFDocument subdividedDocument = createMeshDocument("q 0 0 100 100 re W n /L4S sh Q q 0 0 100 100 re W n /L6S sh Q");
    PDFContentContainerPointer subdividedContainer = build(subdividedDocument, pageKey(subdividedDocument));
    for (const PDFContentNodePointer& shading : Documents::findNodes(*subdividedContainer, PDFContentNodeKind::Shading))
    {
        const PDFContentDisplayShading refused = PDFContentDisplay::getShading(&subdividedDocument, subdividedContainer, shading->getId(), false, options, nullptr);
        QVERIFY2(refused.status == PDFContentDisplayShading::Status::TooLarge, qPrintable(QStringLiteral("%1: %2 %3").arg(shading->getData().resourceName).arg(int(refused.status)).arg(refused.errorText)));
        QVERIFY(refused.picture.isNull());
    }

    // 200 000 triangles of the data are within the limit (all of them at one point, nothing is
    // painted)
    const PDFContentDisplayShading edge = PDFContentDisplay::getShading(&document, container, shadings[1]->getId(), false, options, nullptr);
    QCOMPARE(edge.status, PDFContentDisplayShading::Status::Done);
    QCOMPARE(edge.picture.size(), QSize(100, 100));
    QCOMPARE(edge.picture.pixelColor(50, 50).alpha(), 0);

    // Canceled: before the mesh; while its triangles are painted (a block of 4096 triangles: the
    // triangle of /S4 is subdivided into more than 8192 ones at one pixel per unit) - the questions
    // are the one after the pattern, the one after the meshing, the first block (canceled), the one
    // after the painting
    CanceledControl canceled;
    QCOMPARE(PDFContentDisplay::getShading(&document, container, shadings[4]->getId(), false, options, &canceled).status, PDFContentDisplayShading::Status::Canceled);

    CountingControl painting(3);
    const PDFContentDisplayShading canceledPainting = PDFContentDisplay::getShading(&document, container, shadings[4]->getId(), false, options, &painting);
    QCOMPARE(canceledPainting.status, PDFContentDisplayShading::Status::Canceled);
    QVERIFY(canceledPainting.picture.isNull());
    QCOMPARE(painting.getCount(), 4);

    CountingControl never(1000000);
    QCOMPARE(PDFContentDisplay::getShading(&document, container, shadings[4]->getId(), false, options, &never).status, PDFContentDisplayShading::Status::Done);
    QVERIFY(never.getCount() >= 5);

    // A budget of pixels, which no picture fits (zero pixels are one pixel): one pixel
    options.maximumPixels = 0;
    QCOMPARE(PDFContentDisplay::getShading(&document, container, shadings[4]->getId(), false, options, nullptr).picture.size(), QSize(1, 1));
}

void ContentDisplayTest::countsOfComplexPagePolicy()
{
    // The two numbers of the one complex-page policy of the canvas and the tool GUI: every node of
    // the tree and the segments of the paths. The root, the square
    // (5 segments), the state run "1 0 0 rg", the open path m l (2 segments), the empty group, the
    // text object with its state run "/F1 10 Tf" and its show: 8 nodes, 7 segments.
    PDFDocument document = Documents::createFontsDocument("0 0 10 10 re f 1 0 0 rg 0 0 m 10 10 l S q Q BT /F1 10 Tf (A) Tj ET");
    PDFContentContainerPointer container = build(document, pageKey(document));
    const PDFContentDisplayCounts counts = PDFContentDisplay::getCounts(*container);
    QCOMPARE(counts.nodeCount, size_t(8));
    QCOMPARE(counts.nodeCount, container->getNodeCount());
    QCOMPARE(counts.pathCount, size_t(2));
    QCOMPARE(counts.pathSegmentCount, size_t(7));
    QCOMPARE(counts.glyphCount, size_t(1));

    // A page of many objects and of few long paths gives the same two numbers to both parts
    QByteArray longPath("0 0 m");
    for (int i = 1; i <= 1000; ++i)
    {
        longPath += ' ' + QByteArray::number(i) + " 0 l";
    }
    longPath += " S";
    PDFDocument longDocument = Documents::createDocument(longPath, &Documents::createNoResources);
    PDFContentContainerPointer longContainer = build(longDocument, pageKey(longDocument));
    const PDFContentDisplayCounts longCounts = PDFContentDisplay::getCounts(*longContainer);
    QCOMPARE(longCounts.nodeCount, size_t(2));
    QCOMPARE(longCounts.pathSegmentCount, size_t(1001));
}

void ContentDisplayTest::imageCodestreamHeaders()
{
    auto image = [](const QByteArray& filter, int width, int height, const QByteArray& data) -> ImageDefinition
    {
        return ImageDefinition({ { "Width", PDFObject::createInteger(width) }, { "Height", PDFObject::createInteger(height) },
                                 { "ColorSpace", PDFObject::createName("DeviceGray") }, { "BitsPerComponent", PDFObject::createInteger(8) },
                                 { "Filter", PDFObject::createName(filter) } }, data);
    };

    const QString differentSize = QStringLiteral("The size of the image in its data differs from /Width and /Height.");
    const QString truncated = QStringLiteral("The data of the image end before the image does.");

    // A JPEG of 8 x 8 with the size of its frame header: decoded, the sample 192 everywhere
    const PDFContentDisplayImage decoded = decodeFirstImage(createImageDocument("/Im0 Do", { image("DCTDecode", 8, 8, createGrayJpeg(192, 8, 8, true)) }), PDFContentDisplayImageOptions(), nullptr);
    QCOMPARE(decoded.status, PDFContentDisplayImage::Status::Decoded);
    QCOMPARE(decoded.image.size(), QSize(8, 8));
    QCOMPARE(getPixel(decoded.image, 3, 5), QByteArray("192 192 192 255"));

    // The same data under /Width 1 /Height 1: the decoder would allocate by the frame header, so the
    // dictionary is no bound - refused (SECURITY_TODO item 77)
    const PDFContentDisplayImage smaller = decodeFirstImage(createImageDocument("/Im0 Do", { image("DCTDecode", 1, 1, createGrayJpeg(192, 8, 8, true)) }), PDFContentDisplayImageOptions(), nullptr);
    QCOMPARE(smaller.status, PDFContentDisplayImage::Status::Failed);
    QCOMPARE(smaller.errorText, differentSize);

    // A frame header of 40000 x 40000 with three components (written by hand, B.2.2): 1.6 x 10^9
    // pixels are within 2^31, but 4.8 x 10^9 samples exceed the 32-bit buffer of the decoder
    QByteArray large("\xFF\xD8\xFF\xC0\x00\x11\x08\x9C\x40\x9C\x40\x03\x01\x11\x00\x02\x11\x00\x03\x11\x00", 21);
    const PDFContentDisplayImage tooLarge = decodeFirstImage(createImageDocument("/Im0 Do", { image("DCTDecode", 40000, 40000, large) }), PDFContentDisplayImageOptions(), nullptr);
    QCOMPARE(tooLarge.status, PDFContentDisplayImage::Status::TooLarge);
    QCOMPARE(tooLarge.sourceSize, QSize(40000, 40000));

    // The data end inside of the scan (no EOI): the decoder would not end on them
    const PDFContentDisplayImage cut = decodeFirstImage(createImageDocument("/Im0 Do", { image("DCTDecode", 8, 8, createGrayJpeg(192, 8, 8, false)) }), PDFContentDisplayImageOptions(), nullptr);
    QCOMPARE(cut.status, PDFContentDisplayImage::Status::Failed);
    QCOMPARE(cut.errorText, truncated);

    // No frame header at all
    const PDFContentDisplayImage noHeader = decodeFirstImage(createImageDocument("/Im0 Do", { image("DCTDecode", 8, 8, QByteArray("\xFF\xD8\xFF\xD9", 4)) }), PDFContentDisplayImageOptions(), nullptr);
    QCOMPARE(noHeader.status, PDFContentDisplayImage::Status::Failed);
    QCOMPARE(noHeader.errorText, QStringLiteral("The size of the image cannot be read from its data."));

    // JPEG 2000: the codestream of SIZ 100000 x 100000 (10^10 pixels) under /Width 1 /Height 1; a
    // codestream of 4 x 4 under /Width 2 /Height 2 and inside of the box jp2c of a JP2 file; the same
    // under /Width 4 /Height 4 passes the header and is refused by the decoder (no tiles)
    const PDFContentDisplayImage jpxLarge = decodeFirstImage(createImageDocument("/Im0 Do", { image("JPXDecode", 1, 1, createJpeg2000Codestream(100000, 100000)) }), PDFContentDisplayImageOptions(), nullptr);
    QCOMPARE(jpxLarge.status, PDFContentDisplayImage::Status::TooLarge);

    const PDFContentDisplayImage jpxSmaller = decodeFirstImage(createImageDocument("/Im0 Do", { image("JPXDecode", 2, 2, createJpeg2000Codestream(4, 4)) }), PDFContentDisplayImageOptions(), nullptr);
    QCOMPARE(jpxSmaller.status, PDFContentDisplayImage::Status::Failed);
    QCOMPARE(jpxSmaller.errorText, differentSize);

    // A JP2 file (I.5): the signature box, ftyp, jp2h with ihdr (2 x 2: not read, the codestream
    // decides), jp2c with the codestream
    auto box = [](const char* type, const QByteArray& content)
    {
        const quint32 length = quint32(8 + content.size());
        return bytes({ char(length >> 24), char((length >> 16) & 0xFF), char((length >> 8) & 0xFF), char(length & 0xFF) }) + QByteArray(type, 4) + content;
    };
    const QByteArray imageHeader = QByteArray(3, char(0)) + char(2) + QByteArray(3, char(0)) + char(2) + bytes({ char(0), char(1), char(7), char(7), char(0), char(0) });
    const QByteArray jp2 = box("jP  ", QByteArray("\x0D\x0A\x87\x0A", 4)) + box("ftyp", QByteArray("jp2 \0\0\0\0jp2 ", 12)) + box("jp2h", box("ihdr", imageHeader)) +
                           box("jp2c", createJpeg2000Codestream(4, 4));
    const PDFContentDisplayImage jp2Smaller = decodeFirstImage(createImageDocument("/Im0 Do", { image("JPXDecode", 2, 2, jp2) }), PDFContentDisplayImageOptions(), nullptr);
    QCOMPARE(jp2Smaller.status, PDFContentDisplayImage::Status::Failed);
    QCOMPARE(jp2Smaller.errorText, differentSize);

    const PDFContentDisplayImage jpxSame = decodeFirstImage(createImageDocument("/Im0 Do", { image("JPXDecode", 4, 4, createJpeg2000Codestream(4, 4)) }), PDFContentDisplayImageOptions(), nullptr);
    QCOMPARE(jpxSame.status, PDFContentDisplayImage::Status::Failed);
    QVERIFY(jpxSame.errorText != differentSize);

    // The soft mask is checked as the image: a JPEG mask of a frame header 8 x 8 under /Width 1
    PDFDocument maskedDocument = Documents::createDocument("/Im0 Do", [](PDFDocumentBuilder* builder)
    {
        PDFObject mask = Documents::addStreamObject(builder, { { "Type", PDFObject::createName("XObject") }, { "Subtype", PDFObject::createName("Image") },
                                                               { "Width", PDFObject::createInteger(1) }, { "Height", PDFObject::createInteger(1) },
                                                               { "ColorSpace", PDFObject::createName("DeviceGray") }, { "BitsPerComponent", PDFObject::createInteger(8) },
                                                               { "Filter", PDFObject::createName("DCTDecode") } }, createGrayJpeg(192, 8, 8, true));
        PDFObject masked = Documents::addStreamObject(builder, { { "Type", PDFObject::createName("XObject") }, { "Subtype", PDFObject::createName("Image") },
                                                                 { "Width", PDFObject::createInteger(1) }, { "Height", PDFObject::createInteger(1) },
                                                                 { "ColorSpace", PDFObject::createName("DeviceGray") }, { "BitsPerComponent", PDFObject::createInteger(8) },
                                                                 { "SMask", mask } }, QByteArray(1, char(0)));
        PDFDictionaryBuilder resources;
        resources.addEntry(PDFInplaceOrMemoryString("XObject"), Documents::createDictionaryObject({ { "Im0", masked } }));
        return resources;
    });
    const PDFContentDisplayImage maskRefused = decodeFirstImage(maskedDocument, PDFContentDisplayImageOptions(), nullptr);
    QCOMPARE(maskRefused.status, PDFContentDisplayImage::Status::Failed);
    QCOMPARE(maskRefused.errorText, differentSize);
}

void ContentDisplayTest::imageResourcesInheritedFromCaller()
{
    // The page draws /FmA and defines /Im1 blue; /FmA has its own resources with /Im1 red and /FmB;
    // /FmB has no resources and draws /Im1: the renderer draws the red one of its caller (NOTES.txt
    // 7.8.3, the caller first, then the page), so the display does
    PDFObject callerResources;
    PDFDocument document = Documents::createDocument("/FmA Do", [&callerResources](PDFDocumentBuilder* builder)
    {
        auto addImage = [builder](const QByteArray& rgb)
        {
            return Documents::addStreamObject(builder, { { "Type", PDFObject::createName("XObject") }, { "Subtype", PDFObject::createName("Image") },
                                                         { "Width", PDFObject::createInteger(1) }, { "Height", PDFObject::createInteger(1) },
                                                         { "ColorSpace", PDFObject::createName("DeviceRGB") }, { "BitsPerComponent", PDFObject::createInteger(8) } }, rgb);
        };
        PDFObject red = addImage(QByteArray("\xFF\x00\x00", 3));
        PDFObject blue = addImage(QByteArray("\x00\x00\xFF", 3));
        PDFObject formB = Documents::addStreamObject(builder, { { "Type", PDFObject::createName("XObject") }, { "Subtype", PDFObject::createName("Form") },
                                                                { "BBox", Documents::createIntegerArrayObject({ 0, 0, 100, 100 }) } }, QByteArray("q 10 0 0 10 0 0 cm /Im1 Do Q"));
        callerResources = Documents::createDictionaryObject({ { "XObject", Documents::createDictionaryObject({ { "Im1", red }, { "FmB", formB } }) } });
        PDFObject formA = Documents::addStreamObject(builder, { { "Type", PDFObject::createName("XObject") }, { "Subtype", PDFObject::createName("Form") },
                                                                { "BBox", Documents::createIntegerArrayObject({ 0, 0, 100, 100 }) }, { "Resources", callerResources } }, QByteArray("/FmB Do"));

        PDFDictionaryBuilder resources;
        resources.addEntry(PDFInplaceOrMemoryString("XObject"), Documents::createDictionaryObject({ { "FmA", formA }, { "Im1", blue } }));
        return resources;
    });

    // The key of /FmB from the use in /FmA
    PDFContentContainerPointer page = build(document, pageKey(document));
    const PDFObjectReference formAReference = Documents::findNodes(*page, PDFContentNodeKind::FormUse)[0]->getData().xobject;
    PDFContentContainerPointer formA = build(document, PDFContentContainerKey::createForm(formAReference));
    QVERIFY(formA);
    const PDFObjectReference formBReference = Documents::findNodes(*formA, PDFContentNodeKind::FormUse)[0]->getData().xobject;
    PDFContentContainerPointer formB = build(document, PDFContentContainerKey::createForm(formBReference), callerResources);
    QVERIFY(formB);
    QVERIFY(formB->getInheritedResources().isDictionary());

    PDFContentDisplayImageOptions options;
    options.pageIndex = 0;
    const PDFContentDisplayImage image = PDFContentDisplay::decodeImage(&document, formB, Documents::findNodes(*formB, PDFContentNodeKind::Image)[0]->getId(), options, nullptr);
    QCOMPARE(image.status, PDFContentDisplayImage::Status::Decoded);
    QCOMPARE(getPixel(image.image, 0, 0), QByteArray("255 0 0 255"));

    // Drawn by the page alone (no caller known): the blue one of the page
    PDFContentContainerPointer formOfPage = build(document, PDFContentContainerKey::createForm(formBReference));
    const PDFContentDisplayImage pageImage = PDFContentDisplay::decodeImage(&document, formOfPage, Documents::findNodes(*formOfPage, PDFContentNodeKind::Image)[0]->getId(), options, nullptr);
    QCOMPARE(pageImage.status, PDFContentDisplayImage::Status::Decoded);
    QCOMPARE(getPixel(pageImage.image, 0, 0), QByteArray("0 0 255 255"));
}

void ContentDisplayTest::tilingCellOfSession()
{
    // F1 (R32-8): the cell of a tiling pattern, which an edit session has changed, is painted as the
    // session has it. The pattern /P2 of the tiling pattern documents (/BBox [0 0 20 20], a blue mark [0 0 5 5]) is
    // reached by two paths: the square of the page and the square of the form /FmP (/P2 of the resources of the form is
    // the same object). The picture of 400 pixels is 20 x 20, one pixel a point of the pattern space, the row 0 at the
    // top (y 20): the mark covers the columns 0 - 4 and the rows 15 - 19. Moved by [1 0 0 1 10 10] in the cell it covers
    // the columns 10 - 14 and the rows 5 - 9 - on the tiles of both paths; Undo paints the old cell again.
    PDFDocumentPointer document(new PDFDocument(Documents::createTilingPatternDocument(QByteArray("/Pattern cs /P2 scn 0 0 40 40 re f\n/P3 scn 50 50 10 10 re f\n/FmP Do\n"))));
    PDFContentEditSession session(document, PDFCMSPointer(), nullptr);
    const PDFContentContainerKey pageKey = session.getPageKey(0);
    QString errorText;
    QVERIFY2(session.loadContainer(pageKey, nullptr, &errorText), qPrintable(errorText));
    const PDFContentContainerPointer page = session.getContainer(pageKey);
    const PDFContentNodeId pagePath = Documents::findNodes(*page, PDFContentNodeKind::Path)[0]->getId();
    const PDFObjectReference pattern = PDFContentDisplay::getPatternReference(*page, pagePath, false);
    QVERIFY(pattern.isValid());
    const PDFObjectReference formReference = Documents::findNodes(*page, PDFContentNodeKind::FormUse)[0]->getData().xobject;
    const PDFContentContainerKey formKey = PDFContentContainerKey::createForm(formReference);
    QVERIFY2(session.loadContainer(formKey, nullptr, &errorText), qPrintable(errorText));
    const PDFContentContainerPointer form = session.getContainer(formKey);
    const PDFContentNodeId formPath = Documents::findNodes(*form, PDFContentNodeKind::Path)[0]->getId();
    QCOMPARE(PDFContentDisplay::getPatternReference(*form, formPath, false), pattern);

    const PDFContentContainerKey cellKey = PDFContentContainerKey::createPatternCell(pattern);
    QVERIFY2(session.loadContainer(cellKey, nullptr, &errorText), qPrintable(errorText));
    const PDFContentNodeId mark = Documents::findNodes(*session.getContainer(cellKey), PDFContentNodeKind::Path)[0]->getId();

    PDFContentDisplayImageOptions options;
    options.maximumPixels = 400;
    const auto paint = [&](const PDFContentContainerPointer& container, PDFContentNodeId id)
    {
        return PDFContentDisplay::getTilingCell(document.get(), container, id, false, options, nullptr, session.getContainer(cellKey));
    };

    // The cell as loaded: the mark of the document
    for (const PDFContentDisplayTilingCell& cell : { paint(page, pagePath), paint(form, formPath) })
    {
        QCOMPARE(cell.status, PDFContentDisplayTilingCell::Status::Done);
        QCOMPARE(cell.picture.size(), QSize(20, 20));
        QCOMPARE(getPixel(cell.picture, 2, 17), QByteArray("0 0 255 255"));
        QCOMPARE(getPixel(cell.picture, 12, 7), QByteArray("0 0 0 0"));
    }

    // The mark moved in the session: both tiles show it moved; the document still has the old cell
    QVERIFY2(session.execute(PDFContentCommandFactory::createTransform({ PDFContentNodeReference{ cellKey, mark } }, QTransform(1, 0, 0, 1, 10, 10)), &errorText), qPrintable(errorText));
    for (const PDFContentDisplayTilingCell& cell : { paint(page, pagePath), paint(form, formPath) })
    {
        QCOMPARE(cell.status, PDFContentDisplayTilingCell::Status::Done);
        QCOMPARE(getPixel(cell.picture, 2, 17), QByteArray("0 0 0 0"));
        QCOMPARE(getPixel(cell.picture, 12, 7), QByteArray("0 0 255 255"));
    }
    const PDFContentDisplayTilingCell ofDocument = PDFContentDisplay::getTilingCell(document.get(), page, pagePath, false, options, nullptr);
    QCOMPARE(getPixel(ofDocument.picture, 2, 17), QByteArray("0 0 255 255"));

    // Undo: the old cell again
    QVERIFY(session.undo().has_value());
    for (const PDFContentDisplayTilingCell& cell : { paint(page, pagePath), paint(form, formPath) })
    {
        QCOMPARE(getPixel(cell.picture, 2, 17), QByteArray("0 0 255 255"));
        QCOMPARE(getPixel(cell.picture, 12, 7), QByteArray("0 0 0 0"));
    }

    // R32-8, the resources the cell is painted with (getTilingCellResources, the one source of the painting and of the
    // scene's question, which cells draw other patterns): the cell of /P2 has /Resources << >> in the document; the
    // square of the page painted with /P3 copied into the cell in the session gives the session's cell a /Pattern
    // entry, the document's cell keeps none
    const PDFContentNodeId squareOfP3 = Documents::findNodes(*page, PDFContentNodeKind::Path)[1]->getId();
    const PDFContentNodeReference cellRoot{ cellKey, session.getContainer(cellKey)->getRoot()->getId() };
    QVERIFY2(session.execute(PDFContentCommandFactory::createCopy({ PDFContentNodeReference{ pageKey, squareOfP3 } }, cellRoot, -1, QTransform()), &errorText), qPrintable(errorText));
    // (the returned objects are kept: a dictionary of a temporary object is gone with it - C1 of the fix wave)
    const PDFObject sessionResourcesObject = PDFContentDisplay::getTilingCellResources(document.get(), pattern, session.getContainer(cellKey).get());
    const PDFDictionary* sessionResources = document->getDictionaryFromObject(sessionResourcesObject);
    QVERIFY(sessionResources && sessionResources->hasKey("Pattern"));
    const PDFObject documentResourcesObject = PDFContentDisplay::getTilingCellResources(document.get(), pattern, nullptr);
    const PDFDictionary* documentResources = document->getDictionaryFromObject(documentResourcesObject);
    QVERIFY(documentResources && !documentResources->hasKey("Pattern"));
}

void ContentDisplayTest::nestedCellOfSession()
{
    // The nested cell (FX38): /PI (object 5) - a blue mark [0 0 5 5] in its cell 20 x 20 - is drawn INSIDE of the cell of
    // /PO (object 6), which fills its whole cell [0 0 20 20] with /PI (the pattern matrix of /PI is the identity, so in the
    // cell of /PO the tile of /PI is [0 0 20 20]: ISO 32000-2, 8.7.3.1, the pattern matrix maps to the default space of
    // the content, which paints with it - here the cell). The picture of /PO of 400 pixels is 20 x 20, the row 0 at the
    // top (y 20): the mark covers the columns 0 - 4 and the rows 15 - 19. The mark of /PI moved by [1 0 0 1 10 10] in the
    // session covers the columns 10 - 14 and the rows 5 - 9 of the tile of /PO before Apply; Undo paints the old tile.
    PDFDocumentPointer document(new PDFDocument(createRawDocument("/Pattern cs /PO scn 0 0 40 40 re f\n/PI scn 50 50 10 10 re f\n",
                                                                  "<< /Pattern << /PO 6 0 R /PI 5 0 R >> >>",
                                                                  { patternObject("<< >>", "0 0 1 rg 0 0 5 5 re f"),
                                                                    patternObject("<< /Pattern << /PI 5 0 R >> >>", "/Pattern cs /PI scn 0 0 20 20 re f") })));
    PDFContentEditSession session(document, PDFCMSPointer(), nullptr);
    const PDFContentContainerKey pageKey = session.getPageKey(0);
    QString errorText;
    QVERIFY2(session.loadContainer(pageKey, nullptr, &errorText), qPrintable(errorText));
    const PDFContentContainerPointer page = session.getContainer(pageKey);
    const PDFContentNodeId pagePath = Documents::findNodes(*page, PDFContentNodeKind::Path)[0]->getId();
    const PDFObjectReference outer = PDFContentDisplay::getPatternReference(*page, pagePath, false);
    QCOMPARE(outer, PDFObjectReference(6, 0));
    const PDFObjectReference inner(5, 0);
    const PDFContentContainerKey innerKey = PDFContentContainerKey::createPatternCell(inner);
    QVERIFY2(session.loadContainer(innerKey, nullptr, &errorText), qPrintable(errorText));

    PDFContentDisplayImageOptions options;
    options.maximumPixels = 400;
    const auto paint = [&]()
    {
        return PDFContentDisplay::getTilingCell(document.get(), page, pagePath, false, options, nullptr, changedCells(document.get(), session));
    };

    // Loaded only: no changed cell, the tile of the document
    QVERIFY(changedCells(document.get(), session)->empty());
    PDFContentDisplayTilingCell cell = paint();
    QCOMPARE(cell.status, PDFContentDisplayTilingCell::Status::Done);
    QCOMPARE(cell.picture.size(), QSize(20, 20));
    QCOMPARE(getPixel(cell.picture, 2, 17), QByteArray("0 0 255 255"));
    QCOMPARE(getPixel(cell.picture, 12, 7), QByteArray("0 0 0 0"));

    // The mark of /PI moved in the session: the tile of /PO shows it, before Apply; /PO reaches /PI
    const PDFContentNodeId mark = Documents::findNodes(*session.getContainer(innerKey), PDFContentNodeKind::Path)[0]->getId();
    QVERIFY2(session.execute(PDFContentCommandFactory::createTransform({ PDFContentNodeReference{ innerKey, mark } }, QTransform(1, 0, 0, 1, 10, 10)), &errorText), qPrintable(errorText));
    const PDFContentDisplaySessionCellsPointer cells = changedCells(document.get(), session);
    QCOMPARE(cells->size(), size_t(1));
    QVERIFY(PDFContentDisplay::getReachedPatterns(document.get(), outer, *cells).count(inner));
    cell = paint();
    QCOMPARE(cell.status, PDFContentDisplayTilingCell::Status::Done);
    QCOMPARE(getPixel(cell.picture, 2, 17), QByteArray("0 0 0 0"));
    QCOMPARE(getPixel(cell.picture, 12, 7), QByteArray("0 0 255 255"));

    // Undo: the cell is the loaded one again - the old tile
    QVERIFY(session.undo().has_value());
    cell = paint();
    QCOMPARE(getPixel(cell.picture, 2, 17), QByteArray("0 0 255 255"));
    QCOMPARE(getPixel(cell.picture, 12, 7), QByteArray("0 0 0 0"));
}

void ContentDisplayTest::nestedCellCycleAndSharedNode()
{
    // CLAUDE.md, a walk over the object graph: (a) a cycle - a changed cell of /PI, which uses /PI. The editor refuses
    // to make one (a copy into the cell: "the pattern would draw itself", set_pattern_fill: "A pattern cannot be used
    // inside of its own cell"), so the cell is given to the walk by hand: the square [0 0 10 10] filled with /PI and the
    // blue mark [10 10 5 5]. The walk copies /PI once; inside of the copy /PI stays the reference of the DOCUMENT's /PI
    // (the old cell: the mark [0 0 5 5]), so the copies are finite and the tile ends: the mark of the session (columns
    // 10 - 14, rows 5 - 9) and, inside of the square, the old mark of the document (columns 0 - 4, rows 15 - 19). (b) A
    // node shared by two paths: /PS (object 7) names /PI twice (/PA, /PB) - one copy, the same object at both entries.
    PDFDocumentPointer document(new PDFDocument(createRawDocument("/Pattern cs /PO scn 0 0 40 40 re f\n/PI scn 50 50 10 10 re f\n/PS scn 100 100 40 40 re f\n",
                                                                  "<< /Pattern << /PO 6 0 R /PI 5 0 R /PS 7 0 R >> >>",
                                                                  { patternObject("<< >>", "0 0 1 rg 0 0 5 5 re f"),
                                                                    patternObject("<< /Pattern << /PI 5 0 R >> >>", "/Pattern cs /PI scn 0 0 20 20 re f"),
                                                                    patternObject("<< /Pattern << /PA 5 0 R /PB 5 0 R >> >>", "/Pattern cs /PA scn 0 0 10 20 re f /PB scn 10 0 10 20 re f") })));
    PDFContentEditSession session(document, PDFCMSPointer(), nullptr);
    const PDFContentContainerKey pageKey = session.getPageKey(0);
    QString errorText;
    QVERIFY2(session.loadContainer(pageKey, nullptr, &errorText), qPrintable(errorText));
    const PDFContentContainerPointer page = session.getContainer(pageKey);
    const std::vector<PDFContentNodePointer> paths = Documents::findNodes(*page, PDFContentNodeKind::Path);
    QCOMPARE(paths.size(), size_t(3));
    const PDFObjectReference inner(5, 0);
    const PDFObjectReference outer(6, 0);
    const PDFObjectReference shared(7, 0);

    // The editor refuses the cycle (the answer of the brief: a user cannot build a pattern, which paints itself)
    const PDFContentContainerKey innerKey = PDFContentContainerKey::createPatternCell(inner);
    QVERIFY2(session.loadContainer(innerKey, nullptr, &errorText), qPrintable(errorText));
    const PDFContentNodeReference innerRoot{ innerKey, session.getContainer(innerKey)->getRoot()->getId() };
    QVERIFY(!session.execute(PDFContentCommandFactory::createCopy({ PDFContentNodeReference{ pageKey, paths[1]->getId() } }, innerRoot, -1, QTransform(1, 0, 0, 1, -50, -50)), &errorText));
    QCOMPARE(errorText, QStringLiteral("The copy cannot be placed into this pattern: the pattern would draw itself."));

    PDFDictionaryBuilder cyclePatterns;
    cyclePatterns.addEntry(PDFInplaceOrMemoryString("PI"), PDFObject::createReference(inner));
    PDFDictionaryBuilder cycleResources;
    cycleResources.addEntry(PDFInplaceOrMemoryString("Pattern"), PDFObject::createDictionary(std::move(cyclePatterns)));
    std::shared_ptr<PDFContentDisplaySessionCells> cellMap = std::make_shared<PDFContentDisplaySessionCells>();
    (*cellMap)[inner] = PDFContentDisplaySessionCell{ QByteArray("/Pattern cs /PI scn 0 0 10 10 re f 0 0 1 rg 10 10 5 5 re f"), PDFObject::createDictionary(std::move(cycleResources)) };
    const PDFContentDisplaySessionCellsPointer cells = cellMap;

    // (a) The cell of /PO: one copy (of /PI); inside of it /PI is the reference of the document
    const PDFObject& outerObject = document->getObjectByReference(outer);
    std::set<PDFObjectReference> reached;
    int copies = -1;
    const PDFObject outerResources = PDFContentDisplay::substituteSessionCells(document.get(), outerObject.getStream()->getDictionary()->get("Resources"), *cells, outer, &reached, &copies);
    QCOMPARE(copies, 1);
    QCOMPARE(reached, std::set<PDFObjectReference>({ inner, outer }));
    const PDFDictionary* outerPatterns = document->getDictionaryFromObject(document->getDictionaryFromObject(outerResources)->get("Pattern"));
    QVERIFY(outerPatterns && outerPatterns->get("PI").isStream());
    const PDFDictionary* copyResources = document->getDictionaryFromObject(outerPatterns->get("PI").getStream()->getDictionary()->get("Resources"));
    const PDFDictionary* copyPatterns = copyResources ? document->getDictionaryFromObject(copyResources->get("Pattern")) : nullptr;
    QVERIFY(copyPatterns);
    bool isDocumentReference = false;
    for (size_t i = 0; i < copyPatterns->getCount(); ++i)
    {
        isDocumentReference = isDocumentReference || (copyPatterns->getValue(i).isReference() && copyPatterns->getValue(i).getReference() == inner);
    }
    QVERIFY(isDocumentReference);

    PDFContentDisplayImageOptions options;
    options.maximumPixels = 400;
    const PDFContentDisplayTilingCell cell = PDFContentDisplay::getTilingCell(document.get(), page, paths[0]->getId(), false, options, nullptr, cells);
    QCOMPARE(cell.status, PDFContentDisplayTilingCell::Status::Done);
    QCOMPARE(getPixel(cell.picture, 12, 7), QByteArray("0 0 255 255"));
    QCOMPARE(getPixel(cell.picture, 2, 17), QByteArray("0 0 255 255"));
    QCOMPARE(getPixel(cell.picture, 17, 17), QByteArray("0 0 0 0"));

    // The cell of /PI itself (a cycle at the outer level): it ends and paints
    const PDFContentDisplayTilingCell own = PDFContentDisplay::getTilingCell(document.get(), page, paths[1]->getId(), false, options, nullptr, cells);
    QCOMPARE(own.status, PDFContentDisplayTilingCell::Status::Done);
    QCOMPARE(getPixel(own.picture, 12, 7), QByteArray("0 0 255 255"));

    // (b) /PS names /PI twice: one copy, the same object at both entries
    const PDFObject& sharedObject = document->getObjectByReference(shared);
    copies = -1;
    const PDFObject sharedResources = PDFContentDisplay::substituteSessionCells(document.get(), sharedObject.getStream()->getDictionary()->get("Resources"), *cells, shared, nullptr, &copies);
    QCOMPARE(copies, 1);
    const PDFDictionary* sharedPatterns = document->getDictionaryFromObject(document->getDictionaryFromObject(sharedResources)->get("Pattern"));
    QVERIFY(sharedPatterns && sharedPatterns->get("PA").isStream());
    QVERIFY(sharedPatterns->get("PA") == sharedPatterns->get("PB"));
    QCOMPARE(PDFContentDisplay::getTilingCell(document.get(), page, paths[2]->getId(), false, options, nullptr, cells).status, PDFContentDisplayTilingCell::Status::Done);
}

void ContentDisplayTest::nestedCellDepthBound()
{
    // The bound of the depth: /P0 ... /P9 (objects 5 ... 14), the cell of /Pk fills itself with /Pk+1, the cell of /P9 is
    // the blue mark - the one cell changed in the session. From /P1 the changed /P9 is MAXIMUM_SESSION_CELL_DEPTH (8)
    // levels deep: /P2 ... /P8 are copied (something below them changed) and /P9 - 8 copies. From /P0 it is one level
    // deeper: nothing is copied, the old cells of the document are painted and nothing fails.
    QCOMPARE(PDFContentDisplay::MAXIMUM_SESSION_CELL_DEPTH, 8);
    QList<QByteArray> objects;
    for (int k = 0; k < 9; ++k)
    {
        objects << patternObject("<< /Pattern << /N " + QByteArray::number(6 + k) + " 0 R >> >>", "/Pattern cs /N scn 0 0 20 20 re f");
    }
    objects << patternObject("<< >>", "0 0 1 rg 0 0 5 5 re f");
    PDFDocumentPointer document(new PDFDocument(createRawDocument("/Pattern cs /P0 scn 0 0 40 40 re f\n", "<< /Pattern << /P0 5 0 R >> >>", objects)));
    PDFContentEditSession session(document, PDFCMSPointer(), nullptr);
    QString errorText;
    const PDFContentContainerKey pageKey = session.getPageKey(0);
    QVERIFY2(session.loadContainer(pageKey, nullptr, &errorText), qPrintable(errorText));
    // A cell is loaded after the content, which uses it: /P0 (used by the page), /P1 (used by the cell of /P0), ...
    for (int number = 5; number <= 14; ++number)
    {
        QVERIFY2(session.loadContainer(PDFContentContainerKey::createPatternCell(PDFObjectReference(number, 0)), nullptr, &errorText), qPrintable(errorText));
    }
    const PDFContentContainerKey lastKey = PDFContentContainerKey::createPatternCell(PDFObjectReference(14, 0));
    const PDFContentNodeId mark = Documents::findNodes(*session.getContainer(lastKey), PDFContentNodeKind::Path)[0]->getId();
    QVERIFY2(session.execute(PDFContentCommandFactory::createTransform({ PDFContentNodeReference{ lastKey, mark } }, QTransform(1, 0, 0, 1, 10, 10)), &errorText), qPrintable(errorText));
    const PDFContentDisplaySessionCellsPointer cells = changedCells(document.get(), session);
    QCOMPARE(cells->size(), size_t(1));

    const auto copiesFrom = [&](int number)
    {
        const PDFObject& object = document->getObjectByReference(PDFObjectReference(number, 0));
        int copies = -1;
        PDFContentDisplay::substituteSessionCells(document.get(), object.getStream()->getDictionary()->get("Resources"), *cells, PDFObjectReference(number, 0), nullptr, &copies);
        return copies;
    };
    QCOMPARE(copiesFrom(6), PDFContentDisplay::MAXIMUM_SESSION_CELL_DEPTH);
    QCOMPARE(copiesFrom(5), 0);

    PDFContentDisplayImageOptions options;
    options.maximumPixels = 400;
    const PDFContentContainerPointer page = session.getContainer(pageKey);
    const PDFContentDisplayTilingCell cell = PDFContentDisplay::getTilingCell(document.get(), page, Documents::findNodes(*page, PDFContentNodeKind::Path)[0]->getId(), false, options, nullptr, cells);
    QCOMPARE(cell.status, PDFContentDisplayTilingCell::Status::Done);
}

void ContentDisplayTest::cellOutsideOfThePage()
{
    // The box of the cell is [-60 -60 -40 -40] of the pattern space (ISO 32000-2, 8.7.3.1), a page would not show it: the picture of
    // the cell shows its left half filled by a pattern of red cells 4 x 4 and its right half by a blue shading (the operator sh)
    const QByteArray content = "/Pattern cs /N scn -60 -60 10 20 re f -50 -60 10 20 re W n /S sh";
    const QByteArray cell = "<< /PatternType 1 /PaintType 1 /TilingType 1 /BBox [-60 -60 -40 -40] /XStep 20 /YStep 20 /Resources << /Pattern << /N 6 0 R >> /Shading << /S 7 0 R >> >> /Length " +
                            QByteArray::number(content.size()) + " >>\nstream\n" + content + "\nendstream";
    const QByteArray nestedContent = "1 0 0 rg 0 0 4 4 re f";
    const QByteArray nestedCell = "<< /PatternType 1 /PaintType 1 /TilingType 1 /BBox [0 0 4 4] /XStep 4 /YStep 4 /Resources << >> /Length " + QByteArray::number(nestedContent.size()) + " >>\nstream\n" + nestedContent + "\nendstream";
    const QByteArray shading = "<< /ShadingType 2 /ColorSpace /DeviceRGB /Coords [-60 0 -40 0] /Extend [true true] /Function << /FunctionType 2 /N 1 /Domain [0 1] /C0 [0 0 1] /C1 [0 0 1] >> >>";
    const PDFDocumentPointer document(new PDFDocument(createRawDocument("/Pattern cs /P scn 0 0 40 40 re f\n", "<< /Pattern << /P 5 0 R >> >>", { cell, nestedCell, shading })));
    const PDFContentContainerPointer page = build(*document, pageKey(*document));
    QVERIFY(page);

    PDFContentDisplayImageOptions options;
    options.maximumPixels = 400;
    const PDFContentDisplayTilingCell result = PDFContentDisplay::getTilingCell(document.get(), page, Documents::findNodes(*page, PDFContentNodeKind::Path)[0]->getId(), false, options, nullptr);
    QCOMPARE(result.status, PDFContentDisplayTilingCell::Status::Done);
    QCOMPARE(result.picture.size(), QSize(20, 20));
    for (const int row : { 2, 10, 17 })
    {
        QCOMPARE(getPixel(result.picture, 2, row), QByteArray("255 0 0 255"));
        QCOMPARE(getPixel(result.picture, 7, row), QByteArray("255 0 0 255"));
        QCOMPARE(getPixel(result.picture, 12, row), QByteArray("0 0 255 255"));
        QCOMPARE(getPixel(result.picture, 17, row), QByteArray("0 0 255 255"));
    }
}

void ContentDisplayTest::patternOfMovedObject()
{
    // R-5: a moved object paints with a copy of its pattern with /Matrix x D, a new object of the
    // session. The second path of createTwoTilingPatternsDocument fills with /PC (/Matrix the
    // identity), moved by D = [1 0 0 1 10 0]: the copy has /Matrix [1 0 0 1 10 0]. The shading
    // pattern /PS of createShadingDocument (/Matrix [1 0 0 1 5 5]) moved by [1 0 0 1 0 20]:
    // [1 0 0 1 5 25] (ISO 32000-2, 8.7.3.1).
    PDFDocumentPointer document(new PDFDocument(Documents::createTwoTilingPatternsDocument()));
    PDFContentEditSession session(document, PDFCMSPointer(), nullptr);
    const PDFContentContainerKey key = session.getPageKey(0);
    QString errorText;
    QVERIFY2(session.loadContainer(key, nullptr, &errorText), qPrintable(errorText));
    const PDFContentNodeId pathId = Documents::findNodes(*session.getContainer(key), PDFContentNodeKind::Path)[1]->getId();
    const PDFObject sourcePattern = PDFContentDisplay::getDisplayState(*session.getContainer(key), pathId, createContext(document.get()))->fillColor.patternObject;
    QVERIFY(sourcePattern.isReference());

    QVERIFY2(session.execute(PDFContentCommandFactory::createTransform({ PDFContentNodeReference{ key, pathId } }, QTransform(1, 0, 0, 1, 10, 0)), &errorText), qPrintable(errorText));
    const PDFContentContainerPointer moved = session.getContainer(key);
    const PDFContentEditSnapshotPointer snapshot = session.createSnapshot();
    const PDFObject copy = PDFContentDisplay::getDisplayState(*moved, pathId, createContext(document.get()))->fillColor.patternObject;
    QVERIFY(copy.isReference() && !(copy == sourcePattern) && snapshot->newObjects.count(copy.getReference()));

    PDFContentDisplayImageOptions options;
    options.maximumPixels = 100;
    options.newObjects = &snapshot->newObjects;
    const PDFContentDisplayTilingCell cell = PDFContentDisplay::getTilingCell(document.get(), moved, pathId, false, options, nullptr);
    QCOMPARE(cell.status, PDFContentDisplayTilingCell::Status::Done);
    QVERIFY(isClose(cell.matrix, QTransform(1, 0, 0, 1, 10, 0)));
    QCOMPARE(getPixel(cell.picture, 2, 7), QByteArray("255 0 0 255"));

    // Without the new objects the pattern is not found
    options.newObjects = nullptr;
    QVERIFY(PDFContentDisplay::getTilingCell(document.get(), moved, pathId, false, options, nullptr).status != PDFContentDisplayTilingCell::Status::Done);

    // The cell of the pattern under the use of the moved path: the matrix of the copy
    const PDFContentContainerPointer cellContainer = build(*document, PDFContentContainerKey::createPatternCell(sourcePattern.getReference()));
    QVERIFY(cellContainer);
    const PDFContentDisplayUsePath uses = { PDFContentDisplayUse{ moved, pathId } };
    PDFContentDisplayContext context = createContext(document.get());
    context.newObjects = &snapshot->newObjects;
    const std::optional<QTransform> cellMatrix = PDFContentDisplay::getContainerMatrix(*cellContainer, uses, context);
    QVERIFY(cellMatrix.has_value());
    QVERIFY(isClose(*cellMatrix, QTransform(1, 0, 0, 1, 10, 0)));
    QVERIFY(!PDFContentDisplay::getContainerMatrix(*cellContainer, uses).has_value());

    // Another pattern is no copy of the cell: the first path fills with /PU
    const PDFContentNodeId otherId = Documents::findNodes(*moved, PDFContentNodeKind::Path)[0]->getId();
    QVERIFY(!PDFContentDisplay::getContainerMatrix(*cellContainer, { PDFContentDisplayUse{ moved, otherId } }, context).has_value());

    // New objects written by hand: the stream of /PC with /Matrix [1 0 0 1 7 0] is a copy; with
    // one byte more of the data, or with another /XStep, it is none
    const PDFStream* cellStream = document->getObjectByReference(sourcePattern.getReference()).getStream();
    QVERIFY(cellStream);
    auto makeCopy = [cellStream](bool isContentChanged, bool isDictionaryChanged)
    {
        PDFDictionaryBuilder dictionary(*cellStream->getDictionary());
        dictionary.setEntry(PDFInplaceOrMemoryString("Matrix"), Documents::createIntegerArrayObject({ 1, 0, 0, 1, 7, 0 }));
        if (isDictionaryChanged)
        {
            dictionary.setEntry(PDFInplaceOrMemoryString("XStep"), PDFObject::createInteger(11));
        }
        QByteArray content = *cellStream->getContent();
        if (isContentChanged)
        {
            content += ' ';
        }
        return PDFObject::createStream(PDFStream(std::move(dictionary), std::move(content)));
    };
    const std::map<PDFObjectReference, PDFObject> handMade = { { PDFObjectReference(1, PDFContentEditSession::NEW_OBJECT_GENERATION), makeCopy(false, false) },
                                                               { PDFObjectReference(2, PDFContentEditSession::NEW_OBJECT_GENERATION), makeCopy(true, false) },
                                                               { PDFObjectReference(3, PDFContentEditSession::NEW_OBJECT_GENERATION), makeCopy(false, true) } };
    PDFContentDisplayContext handMadeContext = createContext(document.get());
    handMadeContext.newObjects = &handMade;
    const PDFContentContainerPointer source = build(*document, key);
    for (const auto& [reference, expectedCopy] : std::vector<std::pair<PDFInteger, bool>>{ { 1, true }, { 2, false }, { 3, false } })
    {
        PDFContentStateOverride override;
        override.properties[PDFContentStateProperty::FillColor] = makeColor(QByteArray(), { });
        override.properties[PDFContentStateProperty::FillColor].color.patternObject = PDFObject::createReference(PDFObjectReference(reference, PDFContentEditSession::NEW_OBJECT_GENERATION));
        const PDFContentContainerPointer withCopy = withOverride(source, pathId, override);
        const std::optional<QTransform> handMadeMatrix = PDFContentDisplay::getContainerMatrix(*cellContainer, { PDFContentDisplayUse{ withCopy, pathId } }, handMadeContext);
        QCOMPARE(handMadeMatrix.has_value(), expectedCopy);
        if (expectedCopy)
        {
            QVERIFY(isClose(*handMadeMatrix, QTransform(1, 0, 0, 1, 7, 0)));
        }
    }

    // A shading pattern of a moved path
    PDFDocumentPointer shadingDocument(new PDFDocument(createShadingDocument("/Pattern cs /PS scn 0 0 10 10 re f")));
    PDFContentEditSession shadingSession(shadingDocument, PDFCMSPointer(), nullptr);
    const PDFContentContainerKey shadingKey = shadingSession.getPageKey(0);
    QVERIFY2(shadingSession.loadContainer(shadingKey, nullptr, &errorText), qPrintable(errorText));
    const PDFContentNodeId shadedId = Documents::findNodes(*shadingSession.getContainer(shadingKey), PDFContentNodeKind::Path)[0]->getId();
    QVERIFY2(shadingSession.execute(PDFContentCommandFactory::createTransform({ PDFContentNodeReference{ shadingKey, shadedId } }, QTransform(1, 0, 0, 1, 0, 20)), &errorText), qPrintable(errorText));
    const PDFContentEditSnapshotPointer shadingSnapshot = shadingSession.createSnapshot();
    PDFContentDisplayImageOptions shadingOptions;
    shadingOptions.newObjects = &shadingSnapshot->newObjects;
    const PDFContentDisplayShading shading = PDFContentDisplay::getShading(shadingDocument.get(), shadingSession.getContainer(shadingKey), shadedId, false, shadingOptions, nullptr);
    QCOMPARE(shading.status, PDFContentDisplayShading::Status::Done);
    QVERIFY(isClose(shading.matrix, QTransform(1, 0, 0, 1, 5, 25)));
}

void ContentDisplayTest::boundingBoxOfMiterAndUnpaintedPath()
{
    // 0 0 m 100 10 l 0 20 l S, 2 w, a miter join: at (100 10) the segments make the angle
    // 2 atan(0.1) = 11.42 degrees, the miter length ratio 1 / sin(5.71 degrees) = 10.0499 (ISO
    // 32000-2, 8.4.3.5). Under the miter limit 10 the join is beveled: the outer corners of the
    // two strokes are (100 + 0.0995, 10 -+ 0.995), the right edge 100.0995. Under 11 the miter: its
    // tip lies 1 x 10.0499 from the corner along the bisector, at x 110.0499.
    PDFDocument document = Documents::createDocument("2 w 0 j 10 M 0 0 m 100 10 l 0 20 l S 11 M 0 0 m 100 10 l 0 20 l S", &Documents::createNoResources);
    PDFContentContainerPointer container = build(document, pageKey(document));
    const std::vector<PDFContentNodePointer> paths = Documents::findNodes(*container, PDFContentNodeKind::Path);
    QCOMPARE(paths.size(), size_t(2));
    const PDFContentDisplayBox beveled = PDFContentDisplay::getBoundingBox(*container, paths[0]->getId(), createContext(&document));
    const PDFContentDisplayBox mitered = PDFContentDisplay::getBoundingBox(*container, paths[1]->getId(), createContext(&document));
    QVERIFY2(std::abs(beveled.box.right() - 100.0995) <= 0.005, qPrintable(QString::number(beveled.box.right())));
    QVERIFY2(std::abs(mitered.box.right() - 110.0499) <= 0.005, qPrintable(QString::number(mitered.box.right())));

    // A path, which paints nothing (n without a clip, the painting switched off): the box of its
    // points, no stroke
    PDFDocument unpaintedDocument = Documents::createDocument("4 w 10 20 30 40 re n", &Documents::createNoResources);
    PDFContentContainerPointer unpainted = build(unpaintedDocument, pageKey(unpaintedDocument));
    const PDFContentDisplayBox unpaintedBox = PDFContentDisplay::getBoundingBox(*unpainted, Documents::findNodes(*unpainted, PDFContentNodeKind::Path)[0]->getId(), createContext(&unpaintedDocument));
    QVERIFY(unpaintedBox.isValid && !unpaintedBox.isUnknown);
    QVERIFY(isClose(unpaintedBox.box, QRectF(10, 20, 30, 40), 1e-9));
}

void ContentDisplayTest::boundingBoxOfLongStrokedPath()
{
    // 10 001 segments (m and 10 000 l) over x 0 ... 100, y 0 ... 1, stroked with 2 w, a miter join
    // and the miter limit 10: more than 10 000 segments, so the box is the box of the points
    // enlarged by the reach w / 2 x max(sqrt(2), 10) = 10 - (-10 -10) to (110 11)
    QByteArray content("2 w 0 j 10 M 0 0 m");
    for (int i = 1; i <= 10000; ++i)
    {
        content += ' ' + QByteArray::number(PDFReal(i) / 100.0) + ' ' + QByteArray::number(i % 2) + " l";
    }
    content += " S";
    PDFDocument document = Documents::createDocument(content, &Documents::createNoResources);
    PDFContentContainerPointer container = build(document, pageKey(document));
    const PDFContentNodePointer path = Documents::findNodes(*container, PDFContentNodeKind::Path)[0];
    QCOMPARE(path->getData().path.getSegments().size(), size_t(10001));

    const PDFContentDisplayBox box = PDFContentDisplay::getBoundingBox(*container, path->getId(), createContext(&document));
    QVERIFY(isClose(box.box, QRectF(-10, -10, 120, 21), 1e-9));

    // A round join reaches sqrt(2) x w / 2 (the projecting square cap would): the same path with 1 j
    PDFDocument roundDocument = Documents::createDocument(content.replace("0 j", "1 j"), &Documents::createNoResources);
    PDFContentContainerPointer roundContainer = build(roundDocument, pageKey(roundDocument));
    const PDFContentDisplayBox roundBox = PDFContentDisplay::getBoundingBox(*roundContainer, Documents::findNodes(*roundContainer, PDFContentNodeKind::Path)[0]->getId(), createContext(&roundDocument));
    const PDFReal reach = std::sqrt(2.0);
    QVERIFY(isClose(roundBox.box, QRectF(-reach, -reach, 100 + 2 * reach, 1 + 2 * reach), 1e-9));
}

void ContentDisplayTest::clippedNodesOfTextInMarkedContent()
{
    // The clip of the show A (7 Tr) inside of a marked content of the text object becomes real at
    // ET (ISO 32000-2, 9.3.6): it applies to the rectangle behind the text, not to the show B
    PDFDocument document = Documents::createFontsDocument("BT /F1 10 Tf /Span BMC 7 Tr (A) Tj EMC (B) Tj ET 0 0 10 10 re f");
    PDFContentContainerPointer container = build(document, pageKey(document));
    const std::vector<PDFContentNodePointer> shows = Documents::findNodes(*container, PDFContentNodeKind::TextShow);
    const std::vector<PDFContentNodePointer> paths = Documents::findNodes(*container, PDFContentNodeKind::Path);
    QCOMPARE(shows.size(), size_t(2));
    QCOMPARE(paths.size(), size_t(1));
    QCOMPARE(PDFContentDisplay::getClippedNodes(*container, shows[0]->getId()), (std::vector<PDFContentNodeId>{ paths[0]->getId() }));
}

void ContentDisplayTest::textVerticalCell()
{
    // /FV: /Identity-V, w1 of the CID 65 is -0.7, of the other CIDs -0.9 (/DW2): at 10 Tf the cell of
    // A goes from 0 down to -7 in y and from -5 to 5 in x (ISO 32000-2, 9.7.4.3), with 50 Tz from -10
    // to 10 in the glyph space (x_text = 0.5 x x_glyph); the glyph B (CID 66) down to -9. The cell is
    // the box of a glyph without an outline: a vertical text without a font program has a box.
    PDFDocument document = Documents::createFontsDocument("BT /FV 10 Tf 50 100 Td <00410042> Tj 50 Tz <0041> Tj ET");
    PDFContentContainerPointer container = build(document, pageKey(document));
    const PDFContentDisplayTextPointer text = PDFContentDisplay::getText(*container, Documents::findNodes(*container, PDFContentNodeKind::TextObject)[0]->getId(), createContext(&document));
    QVERIFY(text);
    QCOMPARE(text->glyphs.size(), size_t(3));
    QVERIFY(isClose(text->glyphs[0].cell, QRectF(-5, -7, 10, 7), 1e-9));
    QVERIFY(isClose(text->glyphs[1].cell, QRectF(-5, -9, 10, 9), 1e-9));
    QVERIFY(isClose(text->glyphs[2].cell, QRectF(-10, -7, 20, 7), 1e-9));

    // The box of the text object: the cells, or the outlines where the font is realized - never empty
    const PDFContentDisplayBox box = PDFContentDisplay::getBoundingBox(*container, Documents::findNodes(*container, PDFContentNodeKind::TextObject)[0]->getId(), createContext(&document));
    QVERIFY(!box.box.isEmpty());
    for (const PDFContentDisplayGlyph& glyph : text->glyphs)
    {
        if (!glyph.outline || glyph.outline->isEmpty())
        {
            QVERIFY(box.box.contains(glyph.matrix.mapRect(glyph.cell)));
        }
    }
}

void ContentDisplayTest::textOfStandardFontByAfm()
{
    // An untouched text in Helvetica without /Widths (stage E2, QE.14): the glyphs are laid out by the
    // widths of Helvetica.afm (A 667, B 667, space 278) as the text model lays them out - the canvas and the boxes see
    // the positions of the standard. (A B) at (20, 30) in 10 pt with Tc 1: A at 20, the space at 20 + 6.67 + 1 = 27.67,
    // B at 27.67 + 2.78 + 1 = 31.45; the cell of B is 6.67 wide, the base line ends at 31.45 + 6.67 = 38.12.
    PDFDocument document = Documents::createType3Document("BT /F1 10 Tf 1 Tc 20 30 Td (A B) Tj ET", Documents::Type3Variant::Plain);
    PDFContentContainerPointer container = build(document, pageKey(document));
    const PDFContentNodeId textId = Documents::findNodes(*container, PDFContentNodeKind::TextObject)[0]->getId();
    const PDFContentDisplayTextPointer text = PDFContentDisplay::getText(*container, textId, createContext(&document));
    QVERIFY(text);
    QCOMPARE(text->glyphs.size(), size_t(3));
    QVERIFY(text->runs[0].isComplete);
    QVERIFY(isClose(text->glyphs[0].textMatrix, QTransform(1, 0, 0, 1, 20, 30)));
    QVERIFY(isClose(text->glyphs[1].textMatrix, QTransform(1, 0, 0, 1, 27.67, 30)));
    QVERIFY(isClose(text->glyphs[2].textMatrix, QTransform(1, 0, 0, 1, 31.45, 30)));
    QVERIFY(isClose(text->glyphs[2].cell, QRectF(0, -2, 6.67, 12), 1e-9));
    QCOMPARE(text->lines.size(), size_t(1));
    QVERIFY(isClose(text->lines[0].baseline.p2(), QPointF(38.12, 30)));
}

// ---------------------------------------------------------------- stage E2, fix package FX11
//
// The glyphs of the Type 3 fonts of the document are drawn by the outlines their glyph procedures
// paint (ISO 32000-2, 9.6.4). The fonts are written by hand (createType3GlyphDocument). Unless a row
// says otherwise: /FontMatrix [0.001 0 0 0.001 0 0] and 10 Tf, so the glyph space of the display
// (the text space scaled by |Tfs|, PDFContentDisplayGlyph::matrix) is the glyph space of the font
// times 0.001 x 10 = 0.01; /Widths 1000 make w0 = 1 and the cell x 0 ... 10, y -2 ... 10.

PDFDocument ContentDisplayTest::createType3GlyphDocument(const QByteArray& content, const std::vector<std::pair<int, QByteArray>>& procedures,
                                                         const std::vector<PDFReal>& fontMatrix, const Type3Adjust& adjust)
{
    return Documents::createDocument(content, [&](PDFDocumentBuilder* builder)
    {
        // The font may refer to itself: its reference is known before its dictionary is written
        const PDFObjectReference fontReference = builder->addObject(PDFObject());
        const PDFObject font = PDFObject::createReference(fontReference);

        std::vector<PDFObject> differences;
        Documents::DictionaryEntries charProcs;
        for (const auto& [code, procedure] : procedures)
        {
            const QByteArray name = "g" + QByteArray::number(code);
            differences.push_back(PDFObject::createInteger(code));
            differences.push_back(PDFObject::createName(name));
            charProcs.emplace_back(name, Documents::addStreamObject(builder, Documents::DictionaryEntries(), procedure));
        }

        Documents::DictionaryEntries fontEntries = { { "Type", PDFObject::createName("Font") },
                                                     { "Subtype", PDFObject::createName("Type3") },
                                                     { "FontBBox", Documents::createIntegerArrayObject({ 0, 0, 1000, 1000 }) },
                                                     { "FontMatrix", Documents::createNumberArrayObject(fontMatrix) },
                                                     { "FirstChar", PDFObject::createInteger(0) },
                                                     { "LastChar", PDFObject::createInteger(255) },
                                                     { "Widths", Documents::createIntegerArrayObject(std::vector<PDFInteger>(256, 1000)) },
                                                     { "Encoding", Documents::createDictionaryObject({ { "Type", PDFObject::createName("Encoding") },
                                                                                                       { "Differences", Documents::createArrayObject(std::move(differences)) } }) } };
        Documents::DictionaryEntries pageResources;
        if (adjust)
        {
            adjust(builder, font, fontEntries, charProcs, pageResources);
        }
        else
        {
            fontEntries.emplace_back("Resources", Documents::createDictionaryObject(Documents::DictionaryEntries()));
        }
        fontEntries.emplace_back("CharProcs", Documents::createDictionaryObject(std::move(charProcs)));
        builder->setObject(fontReference, Documents::createDictionaryObject(std::move(fontEntries)));

        PDFDictionaryBuilder resources;
        resources.addEntry(PDFInplaceOrMemoryString("Font"), Documents::createDictionaryObject({ { "T", font } }));
        for (auto& [key, value] : pageResources)
        {
            resources.addEntry(PDFInplaceOrMemoryString(key), std::move(value));
        }
        return resources;
    });
}

PDFContentDisplayTextPointer ContentDisplayTest::getFirstText(const PDFDocument& document)
{
    PDFContentContainerPointer container = build(document, pageKey(document));
    const std::vector<PDFContentNodePointer> texts = container ? Documents::findNodes(*container, PDFContentNodeKind::TextObject) : std::vector<PDFContentNodePointer>();
    return texts.empty() ? nullptr : PDFContentDisplay::getText(*container, texts[0]->getId(), createContext(&document));
}

PDFObject ContentDisplayTest::addForm(PDFDocumentBuilder* builder, PDFObjectReference reference, const QByteArray& content,
                                      const std::vector<PDFReal>& matrix, const PDFObject& resources)
{
    PDFDictionaryBuilder dictionary;
    dictionary.addEntry(PDFInplaceOrMemoryString("Type"), PDFObject::createName("XObject"));
    dictionary.addEntry(PDFInplaceOrMemoryString("Subtype"), PDFObject::createName("Form"));
    dictionary.addEntry(PDFInplaceOrMemoryString("BBox"), Documents::createIntegerArrayObject({ 0, 0, 1000, 1000 }));
    if (!matrix.empty())
    {
        dictionary.addEntry(PDFInplaceOrMemoryString("Matrix"), Documents::createNumberArrayObject(matrix));
    }
    if (!resources.isNull())
    {
        dictionary.addEntry(PDFInplaceOrMemoryString("Resources"), PDFObject(resources));
    }
    dictionary.addEntry(PDFInplaceOrMemoryString(PDF_STREAM_DICT_LENGTH), PDFObject::createInteger(content.size()));

    PDFObject stream = PDFObject::createStream(PDFStream(std::move(dictionary), QByteArray(content)));
    if (reference.isValid())
    {
        builder->setObject(reference, std::move(stream));
        return PDFObject::createReference(reference);
    }
    return PDFObject::createReference(builder->addObject(std::move(stream)));
}

QRectF ContentDisplayTest::getOutlineBox(const PDFContentDisplayGlyph& glyph)
{
    return glyph.outline ? glyph.outline->getBoundingRect() : QRectF();
}

int ContentDisplayTest::getTimeoutFactor()
{
    return qMax(1, qEnvironmentVariableIntValue("PDF4QT_TEST_TIMEOUT_FACTOR"));
}

void ContentDisplayTest::type3GlyphOfRectangle()
{
    // A (d1): the rectangle x 100 ... 500, y 0 ... 700 of the glyph space -> x 1 ... 5, y 0 ... 7; at
    // (20 30) on the page x 21 ... 25, y 30 ... 37. B (d0, no color): the square [0 0 1000 1000] with
    // the hole [250 250 750 750] by the even-odd rule (f*, ISO 32000-2, 8.5.3.3.3), both contours
    // counterclockwise - the rule is kept: (5 5) is not inside, (1 1) is; at x 30 (w0 1 x 10). C: the
    // same contours by the nonzero winding number rule (f): the winding number of (5 5) is 2, inside.
    PDFDocument document = createType3GlyphDocument("BT /T 10 Tf 20 30 Td (ABC) Tj ET",
                                                    { { 65, "1000 0 0 0 600 700 d1 100 0 400 700 re f" },
                                                      { 66, "1000 0 d0 0 0 m 1000 0 l 1000 1000 l 0 1000 l h 250 250 m 750 250 l 750 750 l 250 750 l h f*" },
                                                      { 67, "1000 0 d0 0 0 m 1000 0 l 1000 1000 l 0 1000 l h 250 250 m 750 250 l 750 750 l 250 750 l h f" } },
                                                    { 0.001, 0, 0, 0.001, 0, 0 }, nullptr);
    PDFContentContainerPointer container = build(document, pageKey(document));
    const PDFContentNodeId textId = Documents::findNodes(*container, PDFContentNodeKind::TextObject)[0]->getId();
    const PDFContentNodeId showId = Documents::findNodes(*container, PDFContentNodeKind::TextShow)[0]->getId();
    const PDFContentDisplayTextPointer text = PDFContentDisplay::getText(*container, textId, createContext(&document));
    QVERIFY(text);
    QCOMPARE(text->glyphs.size(), size_t(3));
    QVERIFY(text->runs[0].isType3);
    QCOMPARE(text->coloredGlyphCount, size_t(0));

    const PDFContentDisplayGlyph& a = text->glyphs[0];
    QVERIFY(isClose(getOutlineBox(a), QRectF(1, 0, 4, 7), 1e-9));
    QVERIFY(isClose(a.cell, QRectF(0, -2, 10, 12), 1e-9));
    QVERIFY(isClose(a.matrix.mapRect(getOutlineBox(a)), QRectF(21, 30, 4, 7), 1e-9));

    const PDFContentDisplayGlyph& b = text->glyphs[1];
    QVERIFY(isClose(getOutlineBox(b), QRectF(0, 0, 10, 10), 1e-9));
    const QPainterPath evenOdd = b.outline->createPath(QTransform());
    QCOMPARE(evenOdd.fillRule(), Qt::OddEvenFill);
    QVERIFY(!evenOdd.contains(QPointF(5, 5)));
    QVERIFY(evenOdd.contains(QPointF(1, 1)));

    const PDFContentDisplayGlyph& c = text->glyphs[2];
    const QPainterPath winding = c.outline->createPath(QTransform());
    QCOMPARE(winding.fillRule(), Qt::WindingFill);
    QVERIFY(winding.contains(QPointF(5, 5)));

    // The text co-owns the outlines (they live as long as the text)
    for (const PDFContentDisplayGlyph& glyph : text->glyphs)
    {
        QVERIFY(std::any_of(text->glyphOutlines.cbegin(), text->glyphOutlines.cend(), [&glyph](const auto& outline) { return outline.get() == glyph.outline; }));
    }

    // The boxes take the outlines instead of the cells (the cells would be y 28 ... 40): A x 21 ... 25,
    // y 30 ... 37; B x 30 ... 40, C x 40 ... 50, y 30 ... 40
    QVERIFY(isClose(text->boundingBox, QRectF(21, 30, 29, 10), 1e-9));
    QVERIFY(isClose(text->lines[0].boundingBox, QRectF(21, 30, 29, 10), 1e-9));
    QVERIFY(isClose(PDFContentDisplay::getBoundingBox(*container, textId, createContext(&document)).box, QRectF(21, 30, 29, 10), 1e-9));
    QVERIFY(isClose(PDFContentDisplay::getBoundingBox(*container, showId, createContext(&document)).box, QRectF(21, 30, 29, 10), 1e-9));
}

void ContentDisplayTest::type3GlyphOfFallbackFontForm()
{
    // A glyph in the form of the fallback fonts of the session (PDFContentFontProvider): /FontMatrix
    // [0.001 0 0 0.001 0 0], /Resources << >>, the procedure "<w> 0 d0", the path of the glyph and "f".
    // This is the font of a typed text after Apply Changes, read again from the written document. The
    // path: (100 0) (500 0), a curve from (500 0) by (500 400) (500 700) to (300 700), closed - the
    // curve goes monotonically in x (500 ... 300) and in y (0 ... 700), so the box is x 100 ... 500,
    // y 0 ... 700. At 12 Tf: x 1.2 ... 6, y 0 ... 8.4; at (50 100) on the page x 51.2 ... 56,
    // y 100 ... 108.4. Before the write the canvas took the same path from the provider and mapped it
    // by the same /FontMatrix x |Tfs| (getFallbackOutlines, UnitTestsContentText::displayOfFallbackGlyph):
    // the box does not change by Apply Changes.
    PDFDocument document = createType3GlyphDocument("BT /T 12 Tf 50 100 Td (A) Tj ET",
                                                    { { 65, "556 0 d0\n100 0 m\n500 0 l\n500 400 500 700 300 700 c\nh\nf\n" } },
                                                    { 0.001, 0, 0, 0.001, 0, 0 }, nullptr);
    const PDFContentDisplayTextPointer text = getFirstText(document);
    QVERIFY(text && text->glyphs.size() == 1);
    QVERIFY(isClose(getOutlineBox(text->glyphs[0]), QRectF(1.2, 0, 4.8, 8.4), 1e-9));
    QVERIFY(isClose(text->boundingBox, QRectF(51.2, 100, 4.8, 8.4), 1e-9));
    QCOMPARE(text->coloredGlyphCount, size_t(0));
}

void ContentDisplayTest::type3GlyphOfStroke()
{
    // d1 procedures, which stroke (ISO 32000-2, 8.5.3.2: the stroke is centered on the path, the line
    // width 100; the caps of 8.4.3.3). A: butt caps along (200 500) ... (800 500): x 200 ... 800,
    // y 450 ... 550 -> x 2 ... 8, y 4.5 ... 5.5. B: projecting square caps reach half the width
    // beyond the ends: x 150 ... 850 -> 1.5 ... 8.5. C: the dash [100 100] with the phase 150 (8.4.3.6):
    // the pattern starts 150 into its period of 200 - off up to 250, on 250 ... 350, 450 ... 550,
    // 650 ... 750, off after it: x 250 ... 750 -> 2.5 ... 7.5. D: two squares [0 0 200 200] and
    // [600 600 200 200]: both, the space between them is not inside. E: B fills the square
    // [200 200 400 400] and strokes it by 50 with miter joins: 175 ... 625 -> 1.75 ... 6.25, the
    // inside filled. F: the corner at (800 500), the half of its angle has the tangent 300 / 600 = 0.5 and the sine 0.4472, so the
    // miter length is 2.236 of the line width, over the limit 2: a bevel (8.4.3.5), which ends 50 * 0.4472 = 22.36 behind the
    // corner. The butt caps reach 22.36 and 44.72 from the ends: x 177.64 ... 822.36, y 155.28 ... 844.72. G: the same corner with a
    // round join, which ends 50 behind it: x 177.64 ... 850.
    PDFDocument document = createType3GlyphDocument("BT /T 10 Tf (ABCDEFG) Tj ET",
                                                    { { 65, "1000 0 0 0 1000 1000 d1 100 w 0 J 200 500 m 800 500 l S" },
                                                      { 66, "1000 0 0 0 1000 1000 d1 100 w 2 J 200 500 m 800 500 l S" },
                                                      { 67, "1000 0 0 0 1000 1000 d1 100 w 0 J [100 100] 150 d 200 500 m 800 500 l S" },
                                                      { 68, "1000 0 0 0 1000 1000 d1 0 0 200 200 re f 600 600 200 200 re f" },
                                                      { 69, "1000 0 0 0 1000 1000 d1 50 w 0 J 0 j 200 200 400 400 re B" },
                                                      { 70, "1000 0 0 0 1000 1000 d1 100 w 0 J 0 j 2 M 200 200 m 800 500 l 200 800 l S" },
                                                      { 71, "1000 0 0 0 1000 1000 d1 100 w 0 J 1 j 200 200 m 800 500 l 200 800 l S" } },
                                                    { 0.001, 0, 0, 0.001, 0, 0 }, nullptr);
    const PDFContentDisplayTextPointer text = getFirstText(document);
    QVERIFY(text && text->glyphs.size() == 7);
    QVERIFY(isClose(getOutlineBox(text->glyphs[5]), QRectF(1.7764, 1.5528, 6.4472, 6.8944), 1e-3));
    QVERIFY(isClose(getOutlineBox(text->glyphs[6]), QRectF(1.7764, 1.5528, 6.7236, 6.8944), 1e-2));
    QVERIFY(isClose(getOutlineBox(text->glyphs[0]), QRectF(2, 4.5, 6, 1), 1e-6));
    QVERIFY(isClose(getOutlineBox(text->glyphs[1]), QRectF(1.5, 4.5, 7, 1), 1e-6));
    QVERIFY(isClose(getOutlineBox(text->glyphs[2]), QRectF(2.5, 4.5, 5, 1), 1e-6));

    QVERIFY(isClose(getOutlineBox(text->glyphs[3]), QRectF(0, 0, 8, 8), 1e-6));
    const QPainterPath squares = text->glyphs[3].outline->createPath(QTransform());
    QVERIFY(squares.contains(QPointF(1, 1)));
    QVERIFY(squares.contains(QPointF(7, 7)));
    QVERIFY(!squares.contains(QPointF(4, 4)));

    QVERIFY(isClose(getOutlineBox(text->glyphs[4]), QRectF(1.75, 1.75, 4.5, 4.5), 1e-6));
    QVERIFY(text->glyphs[4].outline->createPath(QTransform()).contains(QPointF(4, 4)));

    // The dashes of C: (3 5) is on the dash 250 ... 350, (4 5) in the gap 350 ... 450
    const QPainterPath dashes = text->glyphs[2].outline->createPath(QTransform());
    QVERIFY(dashes.contains(QPointF(3, 5)));
    QVERIFY(!dashes.contains(QPointF(4, 5)));
}

void ContentDisplayTest::type3GlyphOfImageMask()
{
    // An inline image mask of 2 x 2 samples in the unit square scaled to [0 0 1000 1000] (ISO 32000-2,
    // 8.9.6.2; row 0 is the top). The rows are padded to whole bytes: <80> = 1 0, <40> = 0 1. A: /Decode
    // [1 0] - the sample 1 paints: the left half of the top row (x 0 ... 500, y 500 ... 1000) and the
    // right half of the bottom row (x 500 ... 1000, y 0 ... 500) -> x 0 ... 5, y 5 ... 10 and x 5 ... 10,
    // y 0 ... 5. B: the default /Decode [0 1] - the sample 0 paints: the other two quarters.
    const QByteArray samples = bytes({ 0x80, 0x40 });
    PDFDocument document = createType3GlyphDocument("BT /T 10 Tf (AB) Tj ET",
                                                    { { 65, "1000 0 0 0 1000 1000 d1 q 1000 0 0 1000 0 0 cm BI /W 2 /H 2 /IM true /D [1 0] ID " + samples + " EI Q" },
                                                      { 66, "1000 0 0 0 1000 1000 d1 q 1000 0 0 1000 0 0 cm BI /W 2 /H 2 /IM true ID " + samples + " EI Q" } },
                                                    { 0.001, 0, 0, 0.001, 0, 0 }, nullptr);
    const PDFContentDisplayTextPointer text = getFirstText(document);
    QVERIFY(text && text->glyphs.size() == 2);
    QVERIFY(isClose(getOutlineBox(text->glyphs[0]), QRectF(0, 0, 10, 10), 1e-9));

    const QPainterPath decoded = text->glyphs[0].outline->createPath(QTransform());
    QVERIFY(decoded.contains(QPointF(2.5, 7.5)));
    QVERIFY(decoded.contains(QPointF(7.5, 2.5)));
    QVERIFY(!decoded.contains(QPointF(2.5, 2.5)));
    QVERIFY(!decoded.contains(QPointF(7.5, 7.5)));

    const QPainterPath plain = text->glyphs[1].outline->createPath(QTransform());
    QVERIFY(plain.contains(QPointF(2.5, 2.5)));
    QVERIFY(plain.contains(QPointF(7.5, 7.5)));
    QVERIFY(!plain.contains(QPointF(2.5, 7.5)));
    QVERIFY(!plain.contains(QPointF(7.5, 2.5)));
}

void ContentDisplayTest::type3GlyphOfFormAndClip()
{
    // A: the procedure moves by [1 0 0 1 50 50] and draws the form /Fm with /Matrix [2 0 0 2 100 0]
    // (ISO 32000-2, 8.10.1), which fills [0 0 100 50]: x 2 x 0 + 100 + 50 = 150 ... 350, y 50 ... 150
    // -> x 1.5 ... 3.5, y 0.5 ... 1.5. The /BBox [0 0 1000 1000] of the form contains the rectangle: the
    // clip changes nothing. B: the form /Fc fills [0 0 1500 50] - its /BBox cuts it: the cell.
    // C: a clip W [0 0 600 600] around the square [100 100 200 200] cuts nothing: x 1 ... 3. D: the clip
    // [0 0 200 200] cuts the square: the cell. E: the clip inside of q ... Q is gone after Q: x 1 ... 3.
    PDFDocument document = createType3GlyphDocument("BT /T 10 Tf (ABCDE) Tj ET",
                                                    { { 65, "1000 0 0 0 1000 1000 d1 1 0 0 1 50 50 cm /Fm Do" },
                                                      { 66, "1000 0 0 0 1000 1000 d1 1 0 0 1 50 50 cm /Fc Do" },
                                                      { 67, "1000 0 0 0 1000 1000 d1 0 0 600 600 re W n 100 100 200 200 re f" },
                                                      { 68, "1000 0 0 0 1000 1000 d1 0 0 200 200 re W n 100 100 200 200 re f" },
                                                      { 69, "1000 0 0 0 1000 1000 d1 q 0 0 10 10 re W n Q 100 100 200 200 re f" } },
                                                    { 0.001, 0, 0, 0.001, 0, 0 },
                                                    [](PDFDocumentBuilder* builder, const PDFObject&, Documents::DictionaryEntries& fontEntries, Documents::DictionaryEntries&, Documents::DictionaryEntries&)
    {
        const PDFObject form = addForm(builder, PDFObjectReference(), "0 0 100 50 re f", { 2, 0, 0, 2, 100, 0 }, PDFObject());
        const PDFObject cut = addForm(builder, PDFObjectReference(), "0 0 1500 50 re f", { 1, 0, 0, 1, 0, 0 }, PDFObject());
        fontEntries.emplace_back("Resources", Documents::createDictionaryObject({ { "XObject", Documents::createDictionaryObject({ { "Fm", form }, { "Fc", cut } }) } }));
    });
    const PDFContentDisplayTextPointer text = getFirstText(document);
    QVERIFY(text && text->glyphs.size() == 5);
    QVERIFY(isClose(getOutlineBox(text->glyphs[0]), QRectF(1.5, 0.5, 2, 1), 1e-9));
    QVERIFY(text->glyphs[1].outline == nullptr);
    QVERIFY(isClose(getOutlineBox(text->glyphs[2]), QRectF(1, 1, 2, 2), 1e-9));
    QVERIFY(text->glyphs[3].outline == nullptr);
    QVERIFY(isClose(getOutlineBox(text->glyphs[4]), QRectF(1, 1, 2, 2), 1e-9));
    QCOMPARE(text->coloredGlyphCount, size_t(0));
}

void ContentDisplayTest::type3GlyphOfFontMatrixAndNegativeSize()
{
    // /FontMatrix [0.01 0 0 0.02 0 0] and -10 Tf (ISO 32000-2, 9.4.4: the text rendering matrix scales
    // by Tfs, a negative size mirrors the glyph in both axes). The rectangle x 10 ... 50, y 0 ... 80 of
    // the glyph space -> /FontMatrix x |Tfs|: x 10 x 0.1 = 1 ... 5, y 0 ... 80 x 0.2 = 16. The glyph
    // matrix [Th s 0 0 s 0 Ts] x Tm = [-1 0 0 -1 20 30]: on the page x 20 - 5 ... 20 - 1 = 15 ... 19,
    // y 30 - 16 ... 30 = 14 ... 30. The cell keeps |Tfs|: w0 = 100 x 0.01 = 1, x 0 ... 10.
    PDFDocument document = createType3GlyphDocument("BT /T -10 Tf 20 30 Td (A) Tj ET",
                                                    { { 65, "100 0 0 0 50 80 d1 10 0 40 80 re f" } },
                                                    { 0.01, 0, 0, 0.02, 0, 0 },
                                                    [](PDFDocumentBuilder*, const PDFObject&, Documents::DictionaryEntries& fontEntries, Documents::DictionaryEntries&, Documents::DictionaryEntries&)
    {
        // /Widths 100 in the glyph space (w0 = 100 x 0.01 = 1)
        for (auto& entry : fontEntries)
        {
            if (entry.first == "Widths")
            {
                entry.second = Documents::createIntegerArrayObject(std::vector<PDFInteger>(256, 100));
            }
        }
        fontEntries.emplace_back("Resources", Documents::createDictionaryObject(Documents::DictionaryEntries()));
    });
    PDFContentContainerPointer container = build(document, pageKey(document));
    const PDFContentNodeId textId = Documents::findNodes(*container, PDFContentNodeKind::TextObject)[0]->getId();
    const PDFContentDisplayTextPointer text = PDFContentDisplay::getText(*container, textId, createContext(&document));
    QVERIFY(text && text->glyphs.size() == 1);
    QVERIFY(isClose(text->glyphs[0].matrix, QTransform(-1, 0, 0, -1, 20, 30)));
    QVERIFY(isClose(getOutlineBox(text->glyphs[0]), QRectF(1, 0, 4, 16), 1e-9));
    QVERIFY(isClose(text->glyphs[0].cell, QRectF(0, -2, 10, 12), 1e-9));
    QVERIFY(isClose(PDFContentDisplay::getBoundingBox(*container, textId, createContext(&document)).box, QRectF(15, 14, 4, 16), 1e-9));
}

void ContentDisplayTest::type3ColoredGlyphKeepsCell()
{
    // d0 declares a glyph, which specifies its color (ISO 32000-2, 9.6.4, Table 111): with a color
    // operator (A: rg), gs (B: it may set the transparency), an image, which is no mask (C: Table 111,
    // NOTE 2 - an image sets its colors), a shading (F: sh) it is a colored glyph - the cell, counted.
    // D: d0 without any of them is uncolored - the square [0 0 500 500] -> x 0 ... 5. E: no d0 nor d1
    // (a wrong procedure), drawn as d0: uncolored without a color; G: the same with g - colored.
    PDFDocument document = createType3GlyphDocument("BT /T 10 Tf (ABCDEFG) Tj ET",
                                                    { { 65, "1000 0 d0 1 0 0 rg 0 0 500 500 re f" },
                                                      { 66, "1000 0 d0 /G gs 0 0 500 500 re f" },
                                                      { 67, "1000 0 d0 BI /W 1 /H 1 /BPC 8 /CS /G ID " + bytes({ 0xFF }) + " EI" },
                                                      { 68, "1000 0 d0 0 0 500 500 re f" },
                                                      { 69, "0 0 500 500 re f" },
                                                      { 70, "1000 0 d0 /S sh" },
                                                      { 71, "1 g 0 0 500 500 re f" } },
                                                    { 0.001, 0, 0, 0.001, 0, 0 },
                                                    [](PDFDocumentBuilder*, const PDFObject&, Documents::DictionaryEntries& fontEntries, Documents::DictionaryEntries&, Documents::DictionaryEntries&)
    {
        fontEntries.emplace_back("Resources", Documents::createDictionaryObject({ { "ExtGState", Documents::createDictionaryObject({ { "G", Documents::createDictionaryObject({ { "LW", PDFObject::createInteger(2) } }) } }) } }));
    });
    const PDFContentDisplayTextPointer text = getFirstText(document);
    QVERIFY(text && text->glyphs.size() == 7);
    QVERIFY(text->glyphs[0].outline == nullptr);
    QVERIFY(text->glyphs[1].outline == nullptr);
    QVERIFY(text->glyphs[2].outline == nullptr);
    QVERIFY(isClose(getOutlineBox(text->glyphs[3]), QRectF(0, 0, 5, 5), 1e-9));
    QVERIFY(isClose(getOutlineBox(text->glyphs[4]), QRectF(0, 0, 5, 5), 1e-9));
    QVERIFY(text->glyphs[5].outline == nullptr);
    QVERIFY(text->glyphs[6].outline == nullptr);
    QCOMPARE(text->coloredGlyphCount, size_t(5));

    // The colored glyph A keeps its cell in the box: x 0 ... 10, y -2 ... 10
    QVERIFY(isClose(text->glyphs[0].matrix.mapRect(text->glyphs[0].cell), QRectF(0, -2, 10, 12), 1e-9));
    QVERIFY(text->boundingBox.contains(QRectF(0, -2, 10, 12)));
}

void ContentDisplayTest::type3ShapeGlyphIgnoresColor()
{
    // d1 declares a glyph of shape only: its color operators "shall be ignored and the glyph stream
    // continues to be processed without error" (ISO 32000-2, 9.6.4, Table 111). A: rg before the square
    // [0 0 500 500] - uncolored, x 0 ... 5. B: a pattern set by cs / scn is ignored as well - the square
    // is filled as a shape. C: d1 "shall not include an image" (an image mask is acceptable): the cell,
    // but no colored glyph.
    PDFDocument document = createType3GlyphDocument("BT /T 10 Tf (ABC) Tj ET",
                                                    { { 65, "1000 0 0 0 500 500 d1 1 0 0 rg 0 0 500 500 re f" },
                                                      { 66, "1000 0 0 0 500 500 d1 /Pattern cs /P scn 0 0 500 500 re f" },
                                                      { 67, "1000 0 0 0 500 500 d1 BI /W 1 /H 1 /BPC 8 /CS /G ID " + bytes({ 0xFF }) + " EI" } },
                                                    { 0.001, 0, 0, 0.001, 0, 0 }, nullptr);
    const PDFContentDisplayTextPointer text = getFirstText(document);
    QVERIFY(text && text->glyphs.size() == 3);
    QVERIFY(isClose(getOutlineBox(text->glyphs[0]), QRectF(0, 0, 5, 5), 1e-9));
    QVERIFY(isClose(getOutlineBox(text->glyphs[1]), QRectF(0, 0, 5, 5), 1e-9));
    QVERIFY(text->glyphs[2].outline == nullptr);
    QCOMPARE(text->coloredGlyphCount, size_t(0));
}

void ContentDisplayTest::type3HostileProcedures_data()
{
    QTest::addColumn<int>("variant");

    QTest::newRow("procedure shows its own font") << 0;
    QTest::newRow("form contains itself") << 1;
    QTest::newRow("form drawn twice") << 2;
    QTest::newRow("forms of 2^24 uses") << 3;
    QTest::newRow("forms nested 10 deep") << 4;
    QTest::newRow("code without a procedure") << 5;
    QTest::newRow("procedure which is no stream") << 6;
    QTest::newRow("font matrix not invertible") << 7;
    QTest::newRow("matrix not finite") << 8;
    QTest::newRow("Q without q") << 9;
    QTest::newRow("80000 operations") << 10;
    QTest::newRow("mask of 2048 x 1024 samples") << 11;
    QTest::newRow("stroke of the line width 0") << 12;
    QTest::newRow("dash of a million pieces") << 13;
}

void ContentDisplayTest::type3HostileProcedures()
{
    // Each glyph A gives the cell (hostile input never crashes or hangs), in a time,
    // which a missing limit would exceed by far: 2^24 uses of forms, a million pieces of a dash
    QFETCH(int, variant);

    const QByteArray d1 = "1000 0 0 0 1000 1000 d1 ";
    const QByteArray square = "0 0 500 500 re f";
    const QByteArray huge = "1" + QByteArray(200, '0') + ".0";  // 10^200: twice in cm it is 10^400, not finite
    std::vector<std::pair<int, QByteArray>> procedures;
    std::vector<PDFReal> fontMatrix = { 0.001, 0, 0, 0.001, 0, 0 };
    Type3Adjust adjust;

    switch (variant)
    {
        case 0:
            // The text of the procedure is not followed (9.6.4: a glyph is a content stream of its own)
            procedures = { { 65, d1 + square + " BT /T 1 Tf (A) Tj ET" } };
            adjust = [](PDFDocumentBuilder*, const PDFObject& font, Documents::DictionaryEntries& fontEntries, Documents::DictionaryEntries&, Documents::DictionaryEntries&)
            {
                fontEntries.emplace_back("Resources", Documents::createDictionaryObject({ { "Font", Documents::createDictionaryObject({ { "T", font } }) } }));
            };
            break;

        case 1:
        case 2:
        {
            // 1: the form draws itself; 2: a harmless form drawn twice - one visited set for the glyph
            procedures = { { 65, variant == 1 ? d1 + "/F Do" : d1 + "/F Do /F Do" } };
            const bool isSelf = variant == 1;
            adjust = [isSelf, square](PDFDocumentBuilder* builder, const PDFObject&, Documents::DictionaryEntries& fontEntries, Documents::DictionaryEntries&, Documents::DictionaryEntries&)
            {
                const PDFObjectReference reference = builder->addObject(PDFObject());
                const PDFObject self = PDFObject::createReference(reference);
                addForm(builder, reference, isSelf ? square + " /F Do" : square, {},
                        isSelf ? Documents::createDictionaryObject({ { "XObject", Documents::createDictionaryObject({ { "F", self } }) } }) : PDFObject());
                fontEntries.emplace_back("Resources", Documents::createDictionaryObject({ { "XObject", Documents::createDictionaryObject({ { "F", self } }) } }));
            };
            break;
        }

        case 3:
        case 4:
        {
            // 3: the form i draws the form i + 1 twice, 24 levels; 4: a chain of 10 forms, each drawn once
            const int levels = variant == 3 ? 24 : 10;
            const QByteArray use = variant == 3 ? "/N Do /N Do" : "/N Do";
            procedures = { { 65, d1 + "/N Do" } };
            adjust = [levels, use, square](PDFDocumentBuilder* builder, const PDFObject&, Documents::DictionaryEntries& fontEntries, Documents::DictionaryEntries&, Documents::DictionaryEntries&)
            {
                PDFObject next = addForm(builder, PDFObjectReference(), square, {}, PDFObject());
                for (int i = 0; i < levels; ++i)
                {
                    next = addForm(builder, PDFObjectReference(), use, {}, Documents::createDictionaryObject({ { "XObject", Documents::createDictionaryObject({ { "N", next } }) } }));
                }
                fontEntries.emplace_back("Resources", Documents::createDictionaryObject({ { "XObject", Documents::createDictionaryObject({ { "N", next } }) } }));
            };
            break;
        }

        case 5:
            // The code 65 has no entry of /Differences: its name of the standard encoding (/A) is not in /CharProcs
            procedures = { { 66, d1 + square } };
            break;

        case 6:
            procedures = { { 65, d1 + square } };
            adjust = [](PDFDocumentBuilder*, const PDFObject&, Documents::DictionaryEntries& fontEntries, Documents::DictionaryEntries& charProcs, Documents::DictionaryEntries&)
            {
                charProcs.front().second = PDFObject::createInteger(5);
                fontEntries.emplace_back("Resources", Documents::createDictionaryObject(Documents::DictionaryEntries()));
            };
            break;

        case 7:
            procedures = { { 65, d1 + square } };
            fontMatrix = { 0, 0, 0, 0, 0, 0 };
            break;

        case 8:
            procedures = { { 65, d1 + huge + " 0 0 " + huge + " 0 0 cm " + huge + " 0 0 " + huge + " 0 0 cm " + square } };
            break;

        case 9:
            // The text is invisible (3 Tr): the processor of the tree builder does not run the procedure
            // then - it would end by std::terminate on the extra Q (a proposal for
            // SECURITY_TODO.md); the display draws a Type 3 glyph in every rendering mode (9.3.6)
            procedures = { { 65, d1 + square + " Q" } };
            break;

        case 10:
        {
            QByteArray procedure = d1;
            for (int i = 0; i < 40000; ++i)
            {
                procedure += "q Q ";
            }
            procedures = { { 65, procedure + square } };
            break;
        }

        case 11:
            // 2048 x 1024 = 2^21 samples, twice the limit; 256 bytes per row
            procedures = { { 65, d1 + "q 1000 0 0 1000 0 0 cm BI /W 2048 /H 1024 /IM true ID " + QByteArray(256 * 1024, '\0') + " EI Q" } };
            break;

        case 12:
            procedures = { { 65, d1 + "0 w 0 0 m 500 0 l S" } };
            break;

        case 13:
            // 1000 / (0.001 + 0.001) = 500 000 dashes
            procedures = { { 65, d1 + "10 w [0.001 0.001] 0 d 0 500 m 1000 500 l S" } };
            break;

        default:
            QFAIL("Unknown variant");
    }

    PDFDocument document = createType3GlyphDocument(variant == 9 ? "BT /T 10 Tf 3 Tr (A) Tj ET" :"BT /T 10 Tf (A) Tj ET", procedures, fontMatrix, adjust);
    QElapsedTimer timer;
    timer.start();
    const PDFContentDisplayTextPointer text = getFirstText(document);
    QVERIFY(text);

    // A font matrix, which cannot be inverted: the tree builder lays out no glyph of the show (the
    // processor refuses the text, ISO 32000-2, 9.2.4); the others have the glyph A
    QCOMPARE(text->glyphs.size(), size_t(variant == 7 ? 0 : 1));
    for (const PDFContentDisplayGlyph& glyph : text->glyphs)
    {
        QVERIFY(glyph.outline == nullptr);
    }
    QCOMPARE(text->coloredGlyphCount, size_t(0));
    QVERIFY2(timer.elapsed() < 10000 * getTimeoutFactor(), qPrintable(QString("%1 ms").arg(timer.elapsed())));
}

void ContentDisplayTest::type3QueryBudgetAndCache()
{
    // 64 codes (0x41 ... 0x80), each with the procedure "d1, 15 000 times q Q, the square": the work of
    // one glyph (pdfcontenttype3outline.h: one unit per operator, one per element of a shape) is
    // 1 + 30 000 + 2 operators + 5 elements of the square = 30 008 units. One query has 16 x 65 536 =
    // 1 048 576 units: 34 glyphs take 1 020 272, the 35th would exceed it - 34 outlines, 30 cells (over
    // the budget, not cached). The next query takes the 34 from the cache and makes the other 30.
    QByteArray procedure = "1000 0 0 0 1000 1000 d1 ";
    for (int i = 0; i < 15000; ++i)
    {
        procedure += "q Q ";
    }
    procedure += "0 0 500 500 re f";

    std::vector<std::pair<int, QByteArray>> procedures;
    QByteArray codes;
    for (int code = 0x41; code <= 0x80; ++code)
    {
        procedures.emplace_back(code, procedure);
        codes += QByteArray::number(code, 16);
    }
    PDFDocument document = createType3GlyphDocument("BT /T 10 Tf <" + codes + "> Tj ET", procedures, { 0.001, 0, 0, 0.001, 0, 0 }, nullptr);
    PDFContentContainerPointer container = build(document, pageKey(document));
    const PDFContentNodeId textId = Documents::findNodes(*container, PDFContentNodeKind::TextObject)[0]->getId();

    QElapsedTimer timer;
    timer.start();
    const PDFContentDisplayTextPointer first = PDFContentDisplay::getText(*container, textId, createContext(&document));
    QVERIFY(first && first->glyphs.size() == 64);
    for (size_t i = 0; i < first->glyphs.size(); ++i)
    {
        QCOMPARE(first->glyphs[i].outline != nullptr, i < 34);
    }

    const PDFContentDisplayTextPointer second = PDFContentDisplay::getText(*container, textId, createContext(&document));
    QVERIFY(second && second->glyphs.size() == 64);
    for (const PDFContentDisplayGlyph& glyph : second->glyphs)
    {
        QVERIFY(isClose(getOutlineBox(glyph), QRectF(0, 0, 5, 5), 1e-9));
    }
    QVERIFY2(timer.elapsed() < 30000 * getTimeoutFactor(), qPrintable(QString("%1 ms").arg(timer.elapsed())));
}

void ContentDisplayTest::type3FontWithoutResources()
{
    // A font without /Resources: the names of its procedure are those of the content, which shows the
    // text (ISO 32000-2, 9.6.4 d; NOTES.txt 7.8.3). The page names /Fm the square [0 0 100 100], the
    // form /Fx names /Fm the square [0 0 300 300] and shows the same font: the glyph A is x 0 ... 1 on
    // the page and x 0 ... 3 in the form, also when both are built with one font cache (one font
    // object, as in a session) - such a glyph is not cached by the font alone.
    PDFObjectReference formReference;
    PDFDocument document = createType3GlyphDocument("BT /T 10 Tf (A) Tj ET /Fx Do",
                                                    { { 65, "1000 0 0 0 1000 1000 d1 /Fm Do" } },
                                                    { 0.001, 0, 0, 0.001, 0, 0 },
                                                    [&formReference](PDFDocumentBuilder* builder, const PDFObject& font, Documents::DictionaryEntries&, Documents::DictionaryEntries&, Documents::DictionaryEntries& pageResources)
    {
        const PDFObject small = addForm(builder, PDFObjectReference(), "0 0 100 100 re f", {}, PDFObject());
        const PDFObject large = addForm(builder, PDFObjectReference(), "0 0 300 300 re f", {}, PDFObject());
        formReference = builder->addObject(PDFObject());
        addForm(builder, formReference, "BT /T 10 Tf (A) Tj ET", {},
                Documents::createDictionaryObject({ { "Font", Documents::createDictionaryObject({ { "T", font } }) },
                                                    { "XObject", Documents::createDictionaryObject({ { "Fm", large } }) } }));
        pageResources.emplace_back("XObject", Documents::createDictionaryObject({ { "Fm", small }, { "Fx", PDFObject::createReference(formReference) } }));
    });

    PDFCMSGeneric cms;
    PDFFontCache fontCache(32, 32);
    PDFICCProfileCache iccProfileCache;
    PDFOptionalContentActivity activity(&document, OCUsage::View, nullptr);
    fontCache.setDocument(PDFModifiedDocument(&document, &activity));
    iccProfileCache.setDocument(PDFModifiedDocument(&document, &activity));
    PDFContentBuildContext buildContext;
    buildContext.fontCache = &fontCache;
    buildContext.iccProfileCache = &iccProfileCache;
    buildContext.cms = &cms;
    buildContext.pageIndex = 0;

    PDFContentContainerPointer page = PDFContentTreeBuilder::build(&document, pageKey(document), nullptr, buildContext, PDFContentBuildOptions(), nullptr, nullptr).container;
    PDFContentContainerPointer form = PDFContentTreeBuilder::build(&document, PDFContentContainerKey::createForm(formReference), nullptr, buildContext, PDFContentBuildOptions(), nullptr, nullptr).container;
    QVERIFY(page && form);
    const std::vector<PDFContentNodePointer> pageShows = Documents::findNodes(*page, PDFContentNodeKind::TextShow);
    const std::vector<PDFContentNodePointer> formShows = Documents::findNodes(*form, PDFContentNodeKind::TextShow);
    QVERIFY(pageShows.size() == 1 && formShows.size() == 1);
    QVERIFY(pageShows[0]->getData().textState.font == formShows[0]->getData().textState.font);

    const PDFContentDisplayContext context = createContext(&document);
    const PDFContentDisplayTextPointer pageText = PDFContentDisplay::getText(*page, Documents::findNodes(*page, PDFContentNodeKind::TextObject)[0]->getId(), context);
    const PDFContentDisplayTextPointer formText = PDFContentDisplay::getText(*form, Documents::findNodes(*form, PDFContentNodeKind::TextObject)[0]->getId(), context);
    QVERIFY(pageText && formText);
    QVERIFY(isClose(getOutlineBox(pageText->glyphs[0]), QRectF(0, 0, 1, 1), 1e-9));
    QVERIFY(isClose(getOutlineBox(formText->glyphs[0]), QRectF(0, 0, 3, 3), 1e-9));
}

void ContentDisplayTest::type3Threads()
{
    // Eight threads draw one Type 3 text at once (the canvas and the workers share the cache of the
    // outlines): each one gets the outlines of type3GlyphOfRectangle
    PDFDocument document = createType3GlyphDocument("BT /T 10 Tf 20 30 Td (AB) Tj ET",
                                                    { { 65, "1000 0 0 0 600 700 d1 100 0 400 700 re f" },
                                                      { 66, "1000 0 0 0 1000 1000 d1 100 w 0 J 200 500 m 800 500 l S" } },
                                                    { 0.001, 0, 0, 0.001, 0, 0 }, nullptr);
    PDFContentContainerPointer container = build(document, pageKey(document));
    const PDFContentNodeId textId = Documents::findNodes(*container, PDFContentNodeKind::TextObject)[0]->getId();

    std::atomic<int> failures = 0;
    std::vector<std::thread> threads;
    for (int i = 0; i < 8; ++i)
    {
        threads.emplace_back([&]()
        {
            for (int j = 0; j < 20; ++j)
            {
                const PDFContentDisplayTextPointer text = PDFContentDisplay::getText(*container, textId, createContext(&document));
                if (!text || text->glyphs.size() != 2 || !isClose(getOutlineBox(text->glyphs[0]), QRectF(1, 0, 4, 7), 1e-9) ||
                    !isClose(getOutlineBox(text->glyphs[1]), QRectF(2, 4.5, 6, 1), 1e-6))
                {
                    ++failures;
                }
            }
        });
    }
    for (std::thread& thread : threads)
    {
        thread.join();
    }
    QCOMPARE(failures.load(), 0);
}

void ContentDisplayTest::imageOfAPastedCopy()
{
    // FX12 A.7: the image of createSoftMaskImageDocument (2 x 2 DeviceRGB with its soft mask, drawn under [100 0 0 50
    // 50 60]) copied and pasted in place into another document: before any write the image and its soft mask are new
    // objects of the session there (provisional references); the canvas decodes the image with the new objects of the
    // snapshot - the same samples as the original (red, green / blue, yellow) at the same place, not a failure
    QString errorText;
    const PDFDocumentPointer sourceDocument(new PDFDocument(Documents::createSoftMaskImageDocument()));
    PDFContentEditSession source(sourceDocument, PDFCMSPointer(), nullptr);
    QVERIFY2(source.loadContainer(source.getPageKey(0), nullptr, &errorText), qPrintable(errorText));
    const std::vector<PDFContentNodePointer> sourceImages = Documents::findNodes(*source.getContainer(source.getPageKey(0)), PDFContentNodeKind::Image);
    QCOMPARE(sourceImages.size(), size_t(1));
    const std::optional<PDFContentFragment> fragment = PDFContentFragment::create(&source, { PDFContentNodeReference{ source.getPageKey(0), sourceImages.front()->getId() } }, QRectF(), &errorText);
    QVERIFY2(fragment.has_value(), qPrintable(errorText));

    const PDFDocumentPointer targetDocument(new PDFDocument(Documents::createDocument("0 0 5 5 re f", [](PDFDocumentBuilder*) { return PDFDictionaryBuilder(); })));
    PDFContentEditSession target(targetDocument, PDFCMSPointer(), nullptr);
    const PDFContentContainerKey key = target.getPageKey(0);
    QVERIFY2(target.loadContainer(key, nullptr, &errorText), qPrintable(errorText));
    const PDFContentNodeReference root{ key, target.getContainer(key)->getRoot()->getId() };
    QVERIFY2(target.execute(PDFContentCommandFactory::createPaste(*fragment, root, -1, QTransform()), &errorText), qPrintable(errorText));

    const PDFContentContainerPointer container = target.getContainer(key);
    const std::vector<PDFContentNodePointer> images = Documents::findNodes(*container, PDFContentNodeKind::Image);
    QCOMPARE(images.size(), size_t(1));
    const PDFContentEditSnapshotPointer snapshot = target.createSnapshot();
    QVERIFY(!snapshot->newObjects.empty());

    PDFContentDisplayImageOptions options;
    options.newObjects = &snapshot->newObjects;
    const PDFContentDisplayImage image = PDFContentDisplay::decodeImage(targetDocument.data(), container, images.front()->getId(), options, nullptr);
    QCOMPARE(image.status, PDFContentDisplayImage::Status::Decoded);
    QCOMPARE(image.image.size(), QSize(2, 2));
    QCOMPARE(getPixel(image.image, 0, 0), QByteArray("255 0 0 255"));
    QCOMPARE(getPixel(image.image, 1, 0), QByteArray("0 255 0 255"));
    QCOMPARE(getPixel(image.image, 0, 1), QByteArray("0 0 255 255"));
    QCOMPARE(getPixel(image.image, 1, 1), QByteArray("255 255 0 255"));
    QVERIFY(isClose(image.matrix, QTransform(100, 0, 0, 50, 50, 60)));
}

std::optional<PDFContentFragment> ContentDisplayTest::copyFormUses(const PDFDocument& document, QString* errorText)
{
    PDFContentEditSession source(PDFDocumentPointer(new PDFDocument(document)), PDFCMSPointer(), nullptr);
    if (!source.loadContainer(source.getPageKey(0), nullptr, errorText))
    {
        return std::nullopt;
    }
    std::vector<PDFContentNodeReference> nodes;
    for (const PDFContentNodePointer& use : Documents::findNodes(*source.getContainer(source.getPageKey(0)), PDFContentNodeKind::FormUse))
    {
        nodes.push_back(PDFContentNodeReference{ source.getPageKey(0), use->getId() });
    }
    if (nodes.empty())
    {
        return std::nullopt;
    }
    return PDFContentFragment::create(&source, nodes, QRectF(), errorText);
}

PDFContentContainerPointer ContentDisplayTest::waitForContainer(const PDFContentEditSession* session, const PDFContentContainerKey& key)
{
    const bool isLoaded = QTest::qWaitFor([session, key]() { return session->getContainer(key) != nullptr; }, 30000 * getTimeoutFactor());
    return isLoaded ? session->getContainer(key) : PDFContentContainerPointer();
}

std::vector<PDFContentNodePointer> ContentDisplayTest::formUses(const PDFContentContainerPointer& container)
{
    return container ? Documents::findNodes(*container, PDFContentNodeKind::FormUse) : std::vector<PDFContentNodePointer>();
}

std::unique_ptr<PDFContentEditSession> ContentDisplayTest::pasteIntoNewDocument(const PDFContentFragment& fragment, QString* errorText)
{
    const PDFDocumentPointer document(new PDFDocument(Documents::createDocument("0 0 5 5 re f", [](PDFDocumentBuilder*) { return PDFDictionaryBuilder(); })));
    std::unique_ptr<PDFContentEditSession> session = std::make_unique<PDFContentEditSession>(document, PDFCMSPointer(), nullptr);
    const PDFContentContainerKey key = session->getPageKey(0);
    if (!session->loadContainer(key, nullptr, errorText))
    {
        return nullptr;
    }
    const PDFContentNodeReference root{ key, session->getContainer(key)->getRoot()->getId() };
    if (!session->execute(PDFContentCommandFactory::createPaste(fragment, root, -1, QTransform()), errorText))
    {
        return nullptr;
    }
    return session;
}

void ContentDisplayTest::formOfAPastedCopy()
{
    // CLF (FX12 A.7, form half): the use of /Fm1 (Documents::addFormObject: /BBox [0 0 40 30], /Matrix [2 0 0 2 10 20],
    // the green rectangle "5 5 20 10 re f" of formContent, /Resources with a direct ExtGState) copied and pasted in place
    // into another document. Before any write the form is a new object there (a provisional reference), and its
    // container is loaded after the paste (CLF2: by a worker, containerLoaded from the event loop - until then the use is
    // the outline of its box, as the use of a form of the document): the canvas draws its content. The rectangle is
    // at 2 x (5, 5) + (10, 20) = (20, 30) ... 2 x (25, 15) + (10, 20) = (60, 50) of the page (ISO 32000-2, 8.10.1: the
    // /Matrix of the form, then the CTM of the use - the identity of the page here). The container is read-only (shown,
    // never changed, never written: the writer writes the new object), so the snapshot of the write is what it was
    // before: the page alone, the form as the one new object.
    QString errorText;
    const PDFDocument source = Documents::createDocument(QByteArrayLiteral("/Fm1 Do"), [](PDFDocumentBuilder* builder)
    {
        PDFDictionaryBuilder resources;
        resources.addEntry(PDFInplaceOrMemoryString("XObject"), Documents::createDictionaryObject({ { "Fm1", Documents::addFormObject(builder) } }));
        return resources;
    });
    const std::optional<PDFContentFragment> fragment = copyFormUses(source, &errorText);
    QVERIFY2(fragment.has_value(), qPrintable(errorText));
    const std::unique_ptr<PDFContentEditSession> target = pasteIntoNewDocument(*fragment, &errorText);
    QVERIFY2(target, qPrintable(errorText));

    const PDFContentContainerKey pageKey = target->getPageKey(0);
    const PDFContentContainerPointer page = target->getContainer(pageKey);
    const std::vector<PDFContentNodePointer> formUses = Documents::findNodes(*page, PDFContentNodeKind::FormUse);
    QCOMPARE(formUses.size(), size_t(1));
    const PDFObjectReference formReference = formUses.front()->getData().xobject;
    QCOMPARE(formReference.generation, PDFContentEditSession::NEW_OBJECT_GENERATION);

    const PDFContentContainerKey formKey = PDFContentContainerKey::createForm(formReference);
    QVERIFY(!target->getContainer(formKey));
    const PDFContentContainerPointer form = waitForContainer(target.get(), formKey);
    QVERIFY(form);
    QVERIFY(form->isReadOnly());

    // CLF2 (RC3-8): the container tells why it is read-only (for the GUI)
    const std::vector<PDFContentIssue>& issues = form->getIssues();
    QVERIFY(std::any_of(issues.cbegin(), issues.cend(), [](const PDFContentIssue& issue)
    {
        return issue.kind == PDFContentIssue::Kind::PastedForm && issue.text == QStringLiteral("The content of a pasted form can be changed after the changes are applied.");
    }));
    QVERIFY(isClose(form->getBoundingBox().normalized(), QRectF(0, 0, 40, 30), 1e-9));
    QVERIFY(isClose(form->getMatrix(), QTransform(2, 0, 0, 2, 10, 20)));
    const std::vector<PDFContentNodePointer> paths = Documents::findNodes(*form, PDFContentNodeKind::Path);
    QCOMPARE(paths.size(), size_t(1));

    const PDFContentDisplayContext context = createContext(target->getDocument());
    const PDFContentDisplayUsePath uses = { PDFContentDisplayUse{ page, formUses.front()->getId() } };
    const std::optional<QTransform> matrix = PDFContentDisplay::getContainerMatrix(*form, uses, context);
    QVERIFY(matrix.has_value());
    QVERIFY(isClose(*matrix, QTransform(2, 0, 0, 2, 10, 20)));
    QVERIFY(isClose(PDFContentDisplay::getBoundingBox(*form, paths.front()->getId(), context).box, QRectF(5, 5, 20, 10), 1e-9));
    QVERIFY(isClose(PDFContentDisplay::getBoundingBox(*form, paths.front()->getId(), context, uses).box, QRectF(20, 30, 40, 20), 1e-9));

    // The write: the snapshot has the changed page alone and the form as the one new object (its resources are direct);
    // the written document has the form at a reference of its own, which draws the rectangle at the same place
    const PDFContentEditSnapshotPointer snapshot = target->createSnapshot();
    QCOMPARE(snapshot->containers.size(), size_t(1));
    QVERIFY(snapshot->containers.count(pageKey));
    QCOMPARE(snapshot->newObjects.size(), size_t(1));
    QVERIFY(snapshot->newObjects.count(formReference));

    PDFDocumentBuilder builder(target->getDocument());
    const PDFContentWriteResult result = PDFContentDocumentWriter::write(target->getDocument(), *snapshot, &builder, PDFContentDocumentWriter::Options(), nullptr, nullptr);
    QVERIFY(result.isSuccess());
    const PDFDocumentPointer written(new PDFDocument(builder.build()));
    PDFContentEditSession reread(written, PDFCMSPointer(), nullptr);
    QVERIFY2(reread.loadContainer(reread.getPageKey(0), nullptr, &errorText), qPrintable(errorText));
    const PDFContentContainerPointer rereadPage = reread.getContainer(reread.getPageKey(0));
    const std::vector<PDFContentNodePointer> rereadUses = Documents::findNodes(*rereadPage, PDFContentNodeKind::FormUse);
    QCOMPARE(rereadUses.size(), size_t(1));
    const PDFObjectReference writtenReference = rereadUses.front()->getData().xobject;
    QVERIFY(writtenReference.generation != PDFContentEditSession::NEW_OBJECT_GENERATION);
    QVERIFY2(reread.loadContainer(PDFContentContainerKey::createForm(writtenReference), nullptr, &errorText), qPrintable(errorText));
    const PDFContentContainerPointer rereadForm = reread.getContainer(PDFContentContainerKey::createForm(writtenReference));
    QVERIFY(!rereadForm->isReadOnly());
    const std::vector<PDFContentNodePointer> rereadPaths = Documents::findNodes(*rereadForm, PDFContentNodeKind::Path);
    QCOMPARE(rereadPaths.size(), size_t(1));
    const PDFContentDisplayContext rereadContext = createContext(written.data());
    QVERIFY(isClose(PDFContentDisplay::getBoundingBox(*rereadForm, rereadPaths.front()->getId(), rereadContext,
                                                      { PDFContentDisplayUse{ rereadPage, rereadUses.front()->getId() } }).box, QRectF(20, 30, 40, 20), 1e-9));
}

void ContentDisplayTest::formInsideOfAPastedForm()
{
    // CLF: /Fo (/Matrix [1 0 0 1 50 50], "q 2 0 0 2 0 0 cm /Fi Do Q") draws /Fi ("1 0 0 rg 0 0 10 10 re f"); the use of
    // /Fo pasted into another document: both forms are new objects, both containers are loaded with the paste, the use
    // of /Fi in /Fo names the provisional reference of /Fi. /Fi -> page: its /Matrix (the identity) x the CTM of its
    // use [2 0 0 2 0 0], then the /Matrix of /Fo [1 0 0 1 50 50] x the CTM of the use of /Fo (the identity) - together
    // [2 0 0 2 50 50]: the square (0, 0) ... (10, 10) of /Fi is (50, 50) ... (70, 70) of the page
    QString errorText;
    const PDFDocument source = Documents::createDocument(QByteArrayLiteral("/Fo Do"), [](PDFDocumentBuilder* builder)
    {
        const PDFObject inner = addForm(builder, PDFObjectReference(), QByteArrayLiteral("1 0 0 rg 0 0 10 10 re f"), { }, PDFObject());
        const PDFObject outer = addForm(builder, PDFObjectReference(), QByteArrayLiteral("q 2 0 0 2 0 0 cm /Fi Do Q"), { 1, 0, 0, 1, 50, 50 },
                                        Documents::createDictionaryObject({ { "XObject", Documents::createDictionaryObject({ { "Fi", inner } }) } }));
        PDFDictionaryBuilder resources;
        resources.addEntry(PDFInplaceOrMemoryString("XObject"), Documents::createDictionaryObject({ { "Fo", outer } }));
        return resources;
    });
    const std::optional<PDFContentFragment> fragment = copyFormUses(source, &errorText);
    QVERIFY2(fragment.has_value(), qPrintable(errorText));
    const std::unique_ptr<PDFContentEditSession> target = pasteIntoNewDocument(*fragment, &errorText);
    QVERIFY2(target, qPrintable(errorText));

    const PDFContentContainerPointer page = target->getContainer(target->getPageKey(0));
    const std::vector<PDFContentNodePointer> outerUses = Documents::findNodes(*page, PDFContentNodeKind::FormUse);
    QCOMPARE(outerUses.size(), size_t(1));
    const PDFObjectReference outerReference = outerUses.front()->getData().xobject;
    QCOMPARE(outerReference.generation, PDFContentEditSession::NEW_OBJECT_GENERATION);
    const PDFContentContainerPointer outer = waitForContainer(target.get(), PDFContentContainerKey::createForm(outerReference));
    QVERIFY(outer);
    QVERIFY(outer->isReadOnly());

    const std::vector<PDFContentNodePointer> innerUses = Documents::findNodes(*outer, PDFContentNodeKind::FormUse);
    QCOMPARE(innerUses.size(), size_t(1));
    const PDFObjectReference innerReference = innerUses.front()->getData().xobject;
    QCOMPARE(innerReference.generation, PDFContentEditSession::NEW_OBJECT_GENERATION);
    QVERIFY(innerReference != outerReference);
    const PDFContentContainerPointer inner = waitForContainer(target.get(), PDFContentContainerKey::createForm(innerReference));
    QVERIFY(inner);
    QVERIFY(inner->isReadOnly());
    const std::vector<PDFContentNodePointer> paths = Documents::findNodes(*inner, PDFContentNodeKind::Path);
    QCOMPARE(paths.size(), size_t(1));

    const PDFContentDisplayContext context = createContext(target->getDocument());
    const PDFContentDisplayUsePath uses = { PDFContentDisplayUse{ page, outerUses.front()->getId() }, PDFContentDisplayUse{ outer, innerUses.front()->getId() } };
    const std::optional<QTransform> matrix = PDFContentDisplay::getContainerMatrix(*inner, uses, context);
    QVERIFY(matrix.has_value());
    QVERIFY(isClose(*matrix, QTransform(2, 0, 0, 2, 50, 50)));
    QVERIFY(isClose(PDFContentDisplay::getBoundingBox(*inner, paths.front()->getId(), context, uses).box, QRectF(50, 50, 20, 20), 1e-9));
}

void ContentDisplayTest::pastedFormNamingItself()
{
    // CLF: /Fs draws a blue square and then itself (/Resources << /XObject << /Fs (itself) >> >>, ISO 32000-2 8.10.1 does
    // not allow it; hostile input). The use pasted into another document: /Fs is one new object, its container is
    // loaded once (the walk over its objects has one visited map), the use inside of it names the same provisional
    // reference - the cycle stays; nothing else is loaded (the page and /Fs). The square (0, 0) ... (10, 10) of /Fs is at
    // the same place on the page (no /Matrix, the identity of the use).
    QString errorText;
    const PDFDocument source = Documents::createDocument(QByteArrayLiteral("/Fs Do"), [](PDFDocumentBuilder* builder)
    {
        const PDFObjectReference self = builder->addObject(PDFObject());
        const PDFObject form = addForm(builder, self, QByteArrayLiteral("0 0 1 rg 0 0 10 10 re f /Fs Do"), { },
                                       Documents::createDictionaryObject({ { "XObject", Documents::createDictionaryObject({ { "Fs", PDFObject::createReference(self) } }) } }));
        PDFDictionaryBuilder resources;
        resources.addEntry(PDFInplaceOrMemoryString("XObject"), Documents::createDictionaryObject({ { "Fs", form } }));
        return resources;
    });
    const std::optional<PDFContentFragment> fragment = copyFormUses(source, &errorText);
    QVERIFY2(fragment.has_value(), qPrintable(errorText));
    const std::unique_ptr<PDFContentEditSession> target = pasteIntoNewDocument(*fragment, &errorText);
    QVERIFY2(target, qPrintable(errorText));

    const PDFContentContainerPointer page = target->getContainer(target->getPageKey(0));
    const std::vector<PDFContentNodePointer> pageUses = Documents::findNodes(*page, PDFContentNodeKind::FormUse);
    QCOMPARE(pageUses.size(), size_t(1));
    const PDFObjectReference formReference = pageUses.front()->getData().xobject;
    QCOMPARE(formReference.generation, PDFContentEditSession::NEW_OBJECT_GENERATION);
    const PDFContentContainerPointer form = waitForContainer(target.get(), PDFContentContainerKey::createForm(formReference));
    QVERIFY(form);

    const std::vector<PDFContentNodePointer> innerUses = Documents::findNodes(*form, PDFContentNodeKind::FormUse);
    QCOMPARE(innerUses.size(), size_t(1));
    QCOMPARE(innerUses.front()->getData().xobject, formReference);
    QCOMPARE(target->getContainerKeys().size(), size_t(2));
    QCOMPARE(target->createSnapshot()->newObjects.size(), size_t(1));

    const std::vector<PDFContentNodePointer> paths = Documents::findNodes(*form, PDFContentNodeKind::Path);
    QCOMPARE(paths.size(), size_t(1));
    const PDFContentDisplayContext context = createContext(target->getDocument());
    QVERIFY(isClose(PDFContentDisplay::getBoundingBox(*form, paths.front()->getId(), context, { PDFContentDisplayUse{ page, pageUses.front()->getId() } }).box,
                    QRectF(0, 0, 10, 10), 1e-9));
}

void ContentDisplayTest::pastedFormUndoAndRedo()
{
    // CLF: the paste of formOfAPastedCopy undone - the page has no use of a form - and done again: the use of a new
    // object, whose container is loaded, with the rectangle at (20, 30) ... (60, 50) of the page as before
    QString errorText;
    const PDFDocument source = Documents::createDocument(QByteArrayLiteral("/Fm1 Do"), [](PDFDocumentBuilder* builder)
    {
        PDFDictionaryBuilder resources;
        resources.addEntry(PDFInplaceOrMemoryString("XObject"), Documents::createDictionaryObject({ { "Fm1", Documents::addFormObject(builder) } }));
        return resources;
    });
    const std::optional<PDFContentFragment> fragment = copyFormUses(source, &errorText);
    QVERIFY2(fragment.has_value(), qPrintable(errorText));
    const std::unique_ptr<PDFContentEditSession> target = pasteIntoNewDocument(*fragment, &errorText);
    QVERIFY2(target, qPrintable(errorText));
    const PDFContentContainerKey pageKey = target->getPageKey(0);
    const std::vector<PDFContentNodePointer> pastedUses = Documents::findNodes(*target->getContainer(pageKey), PDFContentNodeKind::FormUse);
    QCOMPARE(pastedUses.size(), size_t(1));
    QVERIFY(waitForContainer(target.get(), PDFContentContainerKey::createForm(pastedUses.front()->getData().xobject)));

    QVERIFY(target->undo().has_value());
    QCOMPARE(Documents::findNodes(*target->getContainer(pageKey), PDFContentNodeKind::FormUse).size(), size_t(0));

    QVERIFY(target->redo().has_value());
    const PDFContentContainerPointer page = target->getContainer(pageKey);
    const std::vector<PDFContentNodePointer> formUses = Documents::findNodes(*page, PDFContentNodeKind::FormUse);
    QCOMPARE(formUses.size(), size_t(1));
    const PDFObjectReference formReference = formUses.front()->getData().xobject;
    QCOMPARE(formReference.generation, PDFContentEditSession::NEW_OBJECT_GENERATION);
    const PDFContentContainerPointer form = target->getContainer(PDFContentContainerKey::createForm(formReference));
    QVERIFY(form);
    const std::vector<PDFContentNodePointer> paths = Documents::findNodes(*form, PDFContentNodeKind::Path);
    QCOMPARE(paths.size(), size_t(1));
    const PDFContentDisplayContext context = createContext(target->getDocument());
    QVERIFY(isClose(PDFContentDisplay::getBoundingBox(*form, paths.front()->getId(), context, { PDFContentDisplayUse{ page, formUses.front()->getId() } }).box,
                    QRectF(20, 30, 40, 20), 1e-9));
}

void ContentDisplayTest::pastedFormWithALargeImage()
{
    // CLF2 (RC3-1): /Fm0 ("q 2400 0 0 2400 0 0 cm /Im0 Do Q") draws /Im0, a DeviceRGB image of 2400 x 2400 samples of 8 bits,
    // every pixel red (255 0 0), not compressed: 2400 x 2400 x 3 = 17 280 000 bytes of stream data - more than 16 MiB
    // (16 777 216), less than PDFContentFragment::MAXIMUM_DATA_SIZE (64 MiB), so the copy is a fragment. The use pasted into
    // another document: the container of the form is loaded, and the canvas decodes its image with the new objects of the
    // session - 2400 x 2400 red pixels under the CTM [2400 0 0 2400 0 0] of the form (ISO 32000-2, 8.9.5: the unit square)
    static constexpr int SIZE = 2400;
    QByteArray samples(qsizetype(SIZE) * SIZE * 3, '\0');
    for (qsizetype i = 0; i < samples.size(); i += 3)
    {
        samples[i] = '\xFF';
    }
    QString errorText;
    const PDFDocument source = Documents::createDocument(QByteArrayLiteral("/Fm0 Do"), [&samples](PDFDocumentBuilder* builder)
    {
        const PDFObject image = Documents::addStreamObject(builder, { { "Type", PDFObject::createName("XObject") },
                                                                      { "Subtype", PDFObject::createName("Image") },
                                                                      { "Width", PDFObject::createInteger(SIZE) },
                                                                      { "Height", PDFObject::createInteger(SIZE) },
                                                                      { "ColorSpace", PDFObject::createName("DeviceRGB") },
                                                                      { "BitsPerComponent", PDFObject::createInteger(8) } }, samples);
        const PDFObject form = addForm(builder, PDFObjectReference(), QByteArrayLiteral("q 2400 0 0 2400 0 0 cm /Im0 Do Q"), { },
                                       Documents::createDictionaryObject({ { "XObject", Documents::createDictionaryObject({ { "Im0", image } }) } }));
        PDFDictionaryBuilder resources;
        resources.addEntry(PDFInplaceOrMemoryString("XObject"), Documents::createDictionaryObject({ { "Fm0", form } }));
        return resources;
    });
    const std::optional<PDFContentFragment> fragment = copyFormUses(source, &errorText);
    QVERIFY2(fragment.has_value(), qPrintable(errorText));
    const std::unique_ptr<PDFContentEditSession> target = pasteIntoNewDocument(*fragment, &errorText);
    QVERIFY2(target, qPrintable(errorText));

    const std::vector<PDFContentNodePointer> uses = formUses(target->getContainer(target->getPageKey(0)));
    QCOMPARE(uses.size(), size_t(1));
    const PDFContentContainerPointer form = waitForContainer(target.get(), PDFContentContainerKey::createForm(uses.front()->getData().xobject));
    QVERIFY(form);
    const std::vector<PDFContentNodePointer> images = Documents::findNodes(*form, PDFContentNodeKind::Image);
    QCOMPARE(images.size(), size_t(1));
    QCOMPARE(images.front()->getData().xobject.generation, PDFContentEditSession::NEW_OBJECT_GENERATION);

    const PDFContentEditSnapshotPointer snapshot = target->createSnapshot();
    PDFContentDisplayImageOptions options;
    options.newObjects = &snapshot->newObjects;
    options.maximumPixels = qint64(SIZE) * SIZE;    // The whole image (the default budget of the canvas is 4 000 000 pixels)
    const PDFContentDisplayImage image = PDFContentDisplay::decodeImage(target->getDocument(), form, images.front()->getId(), options, nullptr);
    QCOMPARE(image.status, PDFContentDisplayImage::Status::Decoded);
    QCOMPARE(image.image.size(), QSize(SIZE, SIZE));
    QCOMPARE(getPixel(image.image, 0, 0), QByteArray("255 0 0 255"));
    QCOMPARE(getPixel(image.image, SIZE - 1, SIZE - 1), QByteArray("255 0 0 255"));
    QVERIFY(isClose(image.matrix, QTransform(2400, 0, 0, 2400, 0, 0)));
}

void ContentDisplayTest::pastedFormsSharedByTwoPaths()
{
    // CLF2 (RC3-4, CLAUDE.md: a node shared by two paths): the page draws /Fa twice and /Fb once; /Fa and /Fb both draw
    // /F1; /Fk (k = 1 ... 16) draws /F(k+1) twice ("/A Do /B Do", both names the same form); /F17 is the blue square. The
    // three uses pasted into another document: 19 new objects (Fa, Fb, F1 ... F17), each one container - the two uses of /Fa
    // name one reference, /Fa and /Fb name the same /F1, the two uses inside of each /Fk the same /F(k+1). Through the
    // paths, /F17 is reached 2 x 2^15 times from /F1 alone: a walk without one visited set would meet 2^17 - 1 objects.
    QString errorText;
    const PDFDocument source = Documents::createDocument(QByteArrayLiteral("/Fa Do /Fa Do /Fb Do"), [](PDFDocumentBuilder* builder)
    {
        PDFObject next = addForm(builder, PDFObjectReference(), QByteArrayLiteral("0 0 1 rg 0 0 10 10 re f"), { }, PDFObject());
        for (int level = 16; level >= 1; --level)
        {
            next = addForm(builder, PDFObjectReference(), QByteArrayLiteral("/A Do /B Do"), { },
                           Documents::createDictionaryObject({ { "XObject", Documents::createDictionaryObject({ { "A", next }, { "B", next } }) } }));
        }
        const PDFObject inner = Documents::createDictionaryObject({ { "XObject", Documents::createDictionaryObject({ { "F1", next } }) } });
        const PDFObject fa = addForm(builder, PDFObjectReference(), QByteArrayLiteral("/F1 Do"), { }, inner);
        const PDFObject fb = addForm(builder, PDFObjectReference(), QByteArrayLiteral("q 1 0 0 1 100 0 cm /F1 Do Q"), { }, inner);
        PDFDictionaryBuilder resources;
        resources.addEntry(PDFInplaceOrMemoryString("XObject"), Documents::createDictionaryObject({ { "Fa", fa }, { "Fb", fb } }));
        return resources;
    });
    const std::optional<PDFContentFragment> fragment = copyFormUses(source, &errorText);
    QVERIFY2(fragment.has_value(), qPrintable(errorText));
    const std::unique_ptr<PDFContentEditSession> target = pasteIntoNewDocument(*fragment, &errorText);
    QVERIFY2(target, qPrintable(errorText));

    const std::vector<PDFContentNodePointer> pageUses = formUses(target->getContainer(target->getPageKey(0)));
    QCOMPARE(pageUses.size(), size_t(3));
    const PDFObjectReference fa = pageUses[0]->getData().xobject;
    const PDFObjectReference fb = pageUses[2]->getData().xobject;
    QCOMPARE(pageUses[1]->getData().xobject, fa);
    QVERIFY(fa != fb);

    const std::vector<PDFContentNodePointer> faUses = formUses(waitForContainer(target.get(), PDFContentContainerKey::createForm(fa)));
    const std::vector<PDFContentNodePointer> fbUses = formUses(waitForContainer(target.get(), PDFContentContainerKey::createForm(fb)));
    QVERIFY(faUses.size() == 1 && fbUses.size() == 1);
    PDFObjectReference current = faUses.front()->getData().xobject;
    QCOMPARE(fbUses.front()->getData().xobject, current);

    std::set<PDFObjectReference> levels;
    for (int level = 1; level <= 16; ++level)
    {
        QVERIFY(levels.insert(current).second);
        const std::vector<PDFContentNodePointer> uses = formUses(waitForContainer(target.get(), PDFContentContainerKey::createForm(current)));
        QVERIFY2(uses.size() == 2, qPrintable(QString("level %1").arg(level)));
        QCOMPARE(uses[0]->getData().xobject, uses[1]->getData().xobject);
        current = uses[0]->getData().xobject;
        QCOMPARE(current.generation, PDFContentEditSession::NEW_OBJECT_GENERATION);
    }
    QVERIFY(levels.insert(current).second);
    const PDFContentContainerPointer last = waitForContainer(target.get(), PDFContentContainerKey::createForm(current));
    QVERIFY(last);
    QCOMPARE(formUses(last).size(), size_t(0));
    QCOMPARE(Documents::findNodes(*last, PDFContentNodeKind::Path).size(), size_t(1));

    QCOMPARE(target->getContainerKeys().size(), size_t(20));
    QCOMPARE(target->createSnapshot()->newObjects.size(), size_t(19));
}

void ContentDisplayTest::pastedFormsNamingEachOther()
{
    // CLF2 (RC3-4): /Fp (the red square, then /Fq) and /Fq (the green square, then /Fp) name each other (hostile input:
    // ISO 32000-2, 8.10.1 does not allow it). The use of /Fp pasted into another document: two new objects, each loaded
    // once - the use inside of each names the other one; the page, /Fp and /Fq are the containers of the session.
    QString errorText;
    const PDFDocument source = Documents::createDocument(QByteArrayLiteral("/Fp Do"), [](PDFDocumentBuilder* builder)
    {
        const PDFObjectReference p = builder->addObject(PDFObject());
        const PDFObjectReference q = builder->addObject(PDFObject());
        addForm(builder, p, QByteArrayLiteral("1 0 0 rg 0 0 10 10 re f /Fq Do"), { },
                Documents::createDictionaryObject({ { "XObject", Documents::createDictionaryObject({ { "Fq", PDFObject::createReference(q) } }) } }));
        addForm(builder, q, QByteArrayLiteral("0 1 0 rg 20 0 10 10 re f /Fp Do"), { },
                Documents::createDictionaryObject({ { "XObject", Documents::createDictionaryObject({ { "Fp", PDFObject::createReference(p) } }) } }));
        PDFDictionaryBuilder resources;
        resources.addEntry(PDFInplaceOrMemoryString("XObject"), Documents::createDictionaryObject({ { "Fp", PDFObject::createReference(p) } }));
        return resources;
    });
    const std::optional<PDFContentFragment> fragment = copyFormUses(source, &errorText);
    QVERIFY2(fragment.has_value(), qPrintable(errorText));
    const std::unique_ptr<PDFContentEditSession> target = pasteIntoNewDocument(*fragment, &errorText);
    QVERIFY2(target, qPrintable(errorText));

    const std::vector<PDFContentNodePointer> pageUses = formUses(target->getContainer(target->getPageKey(0)));
    QCOMPARE(pageUses.size(), size_t(1));
    const PDFObjectReference p = pageUses.front()->getData().xobject;
    const PDFContentContainerPointer formP = waitForContainer(target.get(), PDFContentContainerKey::createForm(p));
    const std::vector<PDFContentNodePointer> pUses = formUses(formP);
    QCOMPARE(pUses.size(), size_t(1));
    const PDFObjectReference q = pUses.front()->getData().xobject;
    QCOMPARE(q.generation, PDFContentEditSession::NEW_OBJECT_GENERATION);
    QVERIFY(q != p);
    const PDFContentContainerPointer formQ = waitForContainer(target.get(), PDFContentContainerKey::createForm(q));
    const std::vector<PDFContentNodePointer> qUses = formUses(formQ);
    QCOMPARE(qUses.size(), size_t(1));
    QCOMPARE(qUses.front()->getData().xobject, p);
    QCOMPARE(Documents::findNodes(*formP, PDFContentNodeKind::Path).size(), size_t(1));
    QCOMPARE(Documents::findNodes(*formQ, PDFContentNodeKind::Path).size(), size_t(1));

    QCOMPARE(target->getContainerKeys().size(), size_t(3));
    QCOMPARE(target->createSnapshot()->newObjects.size(), size_t(2));
}

void ContentDisplayTest::pastedFormsNestedTooDeep()
{
    // CLF2 (RC3-4): a chain of 33 forms - /F1 draws /F2 ... /F32 draws /F33, the blue square (33 tiny objects; a fragment
    // takes 10 000). The use of /F1 pasted into another document: /Fk is drawn at the nesting k (1 for a form of the page),
    // PDFContentEditSession::MAXIMUM_CONTAINER_NESTING = 32 - /F1 ... /F32 are loaded, /F33 is not:
    // its request fails with the reason, and so does its load.
    QString errorText;
    const PDFDocument source = Documents::createDocument(QByteArrayLiteral("/X Do"), [](PDFDocumentBuilder* builder)
    {
        PDFObject next = addForm(builder, PDFObjectReference(), QByteArrayLiteral("0 0 1 rg 0 0 10 10 re f"), { }, PDFObject());
        for (int level = 32; level >= 1; --level)
        {
            next = addForm(builder, PDFObjectReference(), QByteArrayLiteral("/X Do"), { },
                           Documents::createDictionaryObject({ { "XObject", Documents::createDictionaryObject({ { "X", next } }) } }));
        }
        PDFDictionaryBuilder resources;
        resources.addEntry(PDFInplaceOrMemoryString("XObject"), Documents::createDictionaryObject({ { "X", next } }));
        return resources;
    });
    const std::optional<PDFContentFragment> fragment = copyFormUses(source, &errorText);
    QVERIFY2(fragment.has_value(), qPrintable(errorText));
    const std::unique_ptr<PDFContentEditSession> target = pasteIntoNewDocument(*fragment, &errorText);
    QVERIFY2(target, qPrintable(errorText));
    QCOMPARE(target->createSnapshot()->newObjects.size(), size_t(33));

    std::vector<PDFContentNodePointer> uses = formUses(target->getContainer(target->getPageKey(0)));
    for (int level = 1; level <= 32; ++level)
    {
        QVERIFY2(uses.size() == 1, qPrintable(QString("level %1").arg(level)));
        const PDFContentContainerPointer form = waitForContainer(target.get(), PDFContentContainerKey::createForm(uses.front()->getData().xobject));
        QVERIFY2(form, qPrintable(QString("level %1").arg(level)));
        uses = formUses(form);
    }
    QCOMPARE(uses.size(), size_t(1));
    const PDFContentContainerKey deepest = PDFContentContainerKey::createForm(uses.front()->getData().xobject);
    QCOMPARE(deepest.reference.generation, PDFContentEditSession::NEW_OBJECT_GENERATION);

    QList<PDFContentContainerKey> loaded;
    QList<PDFContentContainerKey> failed;
    QStringList failures;
    connect(target.get(), &PDFContentEditSession::containerLoaded, this, [&loaded](const PDFContentContainerKey& key) { loaded.push_back(key); });
    connect(target.get(), &PDFContentEditSession::containerFailed, this, [&failed, &failures](const PDFContentContainerKey& key, const QString& text)
    {
        failed.push_back(key);
        failures.push_back(text);
    });
    target->requestContainer(deepest);
    QTRY_VERIFY_WITH_TIMEOUT(loaded.contains(deepest) || failed.contains(deepest), 30000 * getTimeoutFactor());
    QVERIFY(!loaded.contains(deepest));
    QCOMPARE(failures.value(failed.indexOf(deepest)), QStringLiteral("The forms are nested too deep."));
    QVERIFY(!target->getContainer(deepest));
    QVERIFY(!target->loadContainer(deepest, nullptr, &errorText));
    QCOMPARE(errorText, QStringLiteral("The forms are nested too deep."));
    QCOMPARE(target->getContainerKeys().size(), size_t(33));
}

void ContentDisplayTest::pastedFormRequestedFromTheEventLoop()
{
    // CLF2 (RC3-4, RC3-6): the request of the container of a pasted form is answered from the event loop, never inside of
    // the call (PDFContentEditSession::requestContainer): after the paste nothing is loaded and nothing told yet; a request
    // while the worker builds gives no second answer; a request of the loaded container is answered from the event loop too
    // and keeps the same container
    QString errorText;
    const PDFDocument source = Documents::createDocument(QByteArrayLiteral("/Fm1 Do"), [](PDFDocumentBuilder* builder)
    {
        PDFDictionaryBuilder resources;
        resources.addEntry(PDFInplaceOrMemoryString("XObject"), Documents::createDictionaryObject({ { "Fm1", Documents::addFormObject(builder) } }));
        return resources;
    });
    const std::optional<PDFContentFragment> fragment = copyFormUses(source, &errorText);
    QVERIFY2(fragment.has_value(), qPrintable(errorText));
    const std::unique_ptr<PDFContentEditSession> target = pasteIntoNewDocument(*fragment, &errorText);
    QVERIFY2(target, qPrintable(errorText));
    const std::vector<PDFContentNodePointer> uses = formUses(target->getContainer(target->getPageKey(0)));
    QCOMPARE(uses.size(), size_t(1));
    const PDFContentContainerKey formKey = PDFContentContainerKey::createForm(uses.front()->getData().xobject);

    QList<PDFContentContainerKey> loaded;
    connect(target.get(), &PDFContentEditSession::containerLoaded, this, [&loaded](const PDFContentContainerKey& key) { loaded.push_back(key); });
    QVERIFY(!target->getContainer(formKey));
    target->requestContainer(formKey);
    QVERIFY(loaded.isEmpty());
    QVERIFY(!target->getContainer(formKey));
    QTRY_VERIFY_WITH_TIMEOUT(loaded.contains(formKey), 30000 * getTimeoutFactor());
    QCOMPARE(loaded.count(formKey), qsizetype(1));
    const PDFContentContainerPointer form = target->getContainer(formKey);
    QVERIFY(form);

    loaded.clear();
    target->requestContainer(formKey);
    QVERIFY(loaded.isEmpty());
    QTRY_COMPARE_WITH_TIMEOUT(loaded.size(), qsizetype(1), 30000 * getTimeoutFactor());
    QCOMPARE(loaded.front(), formKey);
    QCOMPARE(target->getContainer(formKey), form);
}

void ContentDisplayTest::twoPastesBeforeTheEventLoop()
{
    // CLF2 (RC3-7 a): two pastes of the use of /Fm1 one after the other, before the event loop runs: the second one adds new
    // objects while the first form is being built, so that build is for an older revision of the new objects - dropped and
    // the form requested again. Both forms (two new objects) are loaded, each the rectangle 5 5 20 10 of formContent.
    QString errorText;
    const PDFDocument source = Documents::createDocument(QByteArrayLiteral("/Fm1 Do"), [](PDFDocumentBuilder* builder)
    {
        PDFDictionaryBuilder resources;
        resources.addEntry(PDFInplaceOrMemoryString("XObject"), Documents::createDictionaryObject({ { "Fm1", Documents::addFormObject(builder) } }));
        return resources;
    });
    const std::optional<PDFContentFragment> fragment = copyFormUses(source, &errorText);
    QVERIFY2(fragment.has_value(), qPrintable(errorText));
    const std::unique_ptr<PDFContentEditSession> target = pasteIntoNewDocument(*fragment, &errorText);
    QVERIFY2(target, qPrintable(errorText));
    const PDFContentContainerKey pageKey = target->getPageKey(0);
    const PDFContentNodeReference root{ pageKey, target->getContainer(pageKey)->getRoot()->getId() };
    QVERIFY2(target->execute(PDFContentCommandFactory::createPaste(*fragment, root, -1, QTransform()), &errorText), qPrintable(errorText));

    const std::vector<PDFContentNodePointer> uses = formUses(target->getContainer(pageKey));
    QCOMPARE(uses.size(), size_t(2));
    QVERIFY(uses[0]->getData().xobject != uses[1]->getData().xobject);
    for (const PDFContentNodePointer& use : uses)
    {
        const PDFContentContainerPointer form = waitForContainer(target.get(), PDFContentContainerKey::createForm(use->getData().xobject));
        QVERIFY(form);
        const std::vector<PDFContentNodePointer> paths = Documents::findNodes(*form, PDFContentNodeKind::Path);
        QCOMPARE(paths.size(), size_t(1));
        QVERIFY(isClose(PDFContentDisplay::getBoundingBox(*form, paths.front()->getId(), createContext(target->getDocument())).box, QRectF(5, 5, 20, 10), 1e-9));
    }
    QCOMPARE(target->getContainerKeys().size(), size_t(3));
}

void ContentDisplayTest::droppedPasteForgetsItsForm()
{
    // CLF2 (RC3-7 c): paste the use of /Fm1 (its container is loaded), undo (the container stays: redo may bring the use
    // back), then another command (a move of the square of the page): the redo step and its new object are dropped - the
    // container of the form goes with it; the session has the page alone and no new object
    QString errorText;
    const PDFDocument source = Documents::createDocument(QByteArrayLiteral("/Fm1 Do"), [](PDFDocumentBuilder* builder)
    {
        PDFDictionaryBuilder resources;
        resources.addEntry(PDFInplaceOrMemoryString("XObject"), Documents::createDictionaryObject({ { "Fm1", Documents::addFormObject(builder) } }));
        return resources;
    });
    const std::optional<PDFContentFragment> fragment = copyFormUses(source, &errorText);
    QVERIFY2(fragment.has_value(), qPrintable(errorText));
    const std::unique_ptr<PDFContentEditSession> target = pasteIntoNewDocument(*fragment, &errorText);
    QVERIFY2(target, qPrintable(errorText));
    const PDFContentContainerKey pageKey = target->getPageKey(0);
    const std::vector<PDFContentNodePointer> uses = formUses(target->getContainer(pageKey));
    QCOMPARE(uses.size(), size_t(1));
    const PDFContentContainerKey formKey = PDFContentContainerKey::createForm(uses.front()->getData().xobject);
    QVERIFY(waitForContainer(target.get(), formKey));

    QVERIFY(target->undo().has_value());
    std::vector<PDFContentContainerKey> keys = target->getContainerKeys();
    QVERIFY(std::find(keys.cbegin(), keys.cend(), formKey) != keys.cend());

    const std::vector<PDFContentNodePointer> paths = Documents::findNodes(*target->getContainer(pageKey), PDFContentNodeKind::Path);
    QCOMPARE(paths.size(), size_t(1));
    QVERIFY2(target->execute(PDFContentCommandFactory::createTransform({ PDFContentNodeReference{ pageKey, paths.front()->getId() } }, QTransform::fromTranslate(1, 0)), &errorText), qPrintable(errorText));
    QVERIFY(!target->getContainer(formKey));
    keys = target->getContainerKeys();
    QCOMPARE(keys, std::vector<PDFContentContainerKey>({ pageKey }));
    QVERIFY(target->createSnapshot()->newObjects.empty());
}

void ContentDisplayTest::danglingReferenceOfAPastedForm()
{
    // CLF2 (RC3-3 a): the page names /Fx an object one past the end of the table of objects of its document - a dangling
    // reference, the null object (ISO 32000-2, 7.3.10). /Fp (no /Resources: it takes those of the page) draws a square and
    // /Fx. /Fp changed in the session (its square moved), its use copied and pasted inside of the same document: the pasted
    // form is a new object (a new stream, FX12 B.20), built from a reading document, whose first fresh object has the
    // number of that dangling reference. The reference stays the null object: no use in the container of the pasted form
    // names a new object (it would be the pasted form itself, if the reference were taken for a fresh one).
    PDFObjectReference resourcesReference;
    const PDFDocument built = Documents::createDocument(QByteArrayLiteral("/Fp Do"), [&resourcesReference](PDFDocumentBuilder* builder)
    {
        resourcesReference = builder->addObject(PDFObject());
        PDFDictionaryBuilder resources;
        resources.addEntry(PDFInplaceOrMemoryString("XObject"), PDFObject::createReference(resourcesReference));
        return resources;
    });
    PDFObjectStorage storage(built.getStorage());
    const PDFInteger pastTheEnd = PDFInteger(storage.getObjects().size());
    PDFDictionaryBuilder formDictionary;
    formDictionary.addEntry(PDFInplaceOrMemoryString("Type"), PDFObject::createName("XObject"));
    formDictionary.addEntry(PDFInplaceOrMemoryString("Subtype"), PDFObject::createName("Form"));
    formDictionary.addEntry(PDFInplaceOrMemoryString("BBox"), Documents::createIntegerArrayObject({ 0, 0, 1000, 1000 }));
    const QByteArray formContent = QByteArrayLiteral("0 0 1 rg 10 10 20 20 re f /Fx Do");
    formDictionary.addEntry(PDFInplaceOrMemoryString(PDF_STREAM_DICT_LENGTH), PDFObject::createInteger(formContent.size()));
    const PDFObjectReference formReference = storage.addObject(PDFObject::createStream(PDFStream(std::move(formDictionary), QByteArray(formContent))));
    QCOMPARE(formReference.objectNumber, pastTheEnd);
    const PDFInteger danglingNumber = pastTheEnd + 1;
    storage.setObject(resourcesReference, Documents::createDictionaryObject({ { "Fp", PDFObject::createReference(formReference) },
                                                                              { "Fx", PDFObject::createReference(PDFObjectReference(danglingNumber, 0)) } }));
    QCOMPARE(PDFInteger(storage.getObjects().size()), danglingNumber);
    const PDFDocumentPointer document(new PDFDocument(std::move(storage), built.getInfo()->version, QByteArray()));

    QString errorText;
    PDFContentEditSession session(document, PDFCMSPointer(), nullptr);
    const PDFContentContainerKey pageKey = session.getPageKey(0);
    QVERIFY2(session.loadContainer(pageKey, nullptr, &errorText), qPrintable(errorText));
    const std::vector<PDFContentNodePointer> pageUses = formUses(session.getContainer(pageKey));
    QCOMPARE(pageUses.size(), size_t(1));
    const PDFContentContainerKey documentFormKey = PDFContentContainerKey::createForm(pageUses.front()->getData().xobject);
    QCOMPARE(documentFormKey.reference, formReference);
    QVERIFY2(session.loadContainer(documentFormKey, nullptr, &errorText), qPrintable(errorText));
    const std::vector<PDFContentNodePointer> documentPaths = Documents::findNodes(*session.getContainer(documentFormKey), PDFContentNodeKind::Path);
    QCOMPARE(documentPaths.size(), size_t(1));
    QVERIFY2(session.execute(PDFContentCommandFactory::createTransform({ PDFContentNodeReference{ documentFormKey, documentPaths.front()->getId() } }, QTransform::fromTranslate(5, 0)), &errorText),
             qPrintable(errorText));

    const std::optional<PDFContentFragment> fragment = PDFContentFragment::create(&session, { PDFContentNodeReference{ pageKey, pageUses.front()->getId() } }, QRectF(), &errorText);
    QVERIFY2(fragment.has_value(), qPrintable(errorText));
    const PDFContentNodeReference root{ pageKey, session.getContainer(pageKey)->getRoot()->getId() };
    QVERIFY2(session.execute(PDFContentCommandFactory::createPaste(*fragment, root, -1, QTransform()), &errorText), qPrintable(errorText));

    const std::vector<PDFContentNodePointer> uses = formUses(session.getContainer(pageKey));
    QCOMPARE(uses.size(), size_t(2));
    const PDFObjectReference pasted = uses[1]->getData().xobject;
    QCOMPARE(pasted.generation, PDFContentEditSession::NEW_OBJECT_GENERATION);
    const PDFContentContainerPointer form = waitForContainer(&session, PDFContentContainerKey::createForm(pasted));
    QVERIFY(form);
    QCOMPARE(Documents::findNodes(*form, PDFContentNodeKind::Path).size(), size_t(1));
    for (const PDFContentNodePointer& use : formUses(form))
    {
        QVERIFY(use->getData().xobject.generation != PDFContentEditSession::NEW_OBJECT_GENERATION);
    }
    for (const PDFContentResources::Entry& entry : form->getResources().getEntries(PDFContentResourceCategory::XObject))
    {
        QVERIFY(!entry.object.isReference() || entry.object.getReference().generation != PDFContentEditSession::NEW_OBJECT_GENERATION);
    }
}

void ContentDisplayTest::commandInAPastedFormIsRefused()
{
    // CLF2 (RC3-8): the JSON of a transform naming the rectangle inside of a pasted form ("p1:<use>/<path>")
    // is read, and the command is refused with its own reason - the content of the pasted form is shown only until the
    // changes are applied - not with the reason of a content, which cannot be decoded; nothing is pushed
    QString errorText;
    const PDFDocument source = Documents::createDocument(QByteArrayLiteral("/Fm1 Do"), [](PDFDocumentBuilder* builder)
    {
        PDFDictionaryBuilder resources;
        resources.addEntry(PDFInplaceOrMemoryString("XObject"), Documents::createDictionaryObject({ { "Fm1", Documents::addFormObject(builder) } }));
        return resources;
    });
    const std::optional<PDFContentFragment> fragment = copyFormUses(source, &errorText);
    QVERIFY2(fragment.has_value(), qPrintable(errorText));
    const std::unique_ptr<PDFContentEditSession> target = pasteIntoNewDocument(*fragment, &errorText);
    QVERIFY2(target, qPrintable(errorText));
    const std::vector<PDFContentNodePointer> uses = formUses(target->getContainer(target->getPageKey(0)));
    QCOMPARE(uses.size(), size_t(1));
    const PDFContentContainerPointer form = waitForContainer(target.get(), PDFContentContainerKey::createForm(uses.front()->getData().xobject));
    QVERIFY(form);
    const std::vector<PDFContentNodePointer> paths = Documents::findNodes(*form, PDFContentNodeKind::Path);
    QCOMPARE(paths.size(), size_t(1));

    const QJsonObject json({ { "type", "transform" },
                             { "ids", QJsonArray({ QStringLiteral("p1:%1/%2").arg(uses.front()->getId().value).arg(paths.front()->getId().value) }) },
                             { "matrix", QJsonArray({ 1, 0, 0, 1, 5, 0 }) } });
    std::vector<QString> errors;
    const PDFContentCommandPointer command = PDFContentCommandFactory::fromJson(json, target.get(), QStringLiteral("operations.items[0]"), &errors);
    QVERIFY2(command && errors.empty(), errors.empty() ? "" : qPrintable(errors.front()));
    QVERIFY(!target->execute(command, &errorText));
    QCOMPARE(errorText, QStringLiteral("The content of a pasted form can be changed after the changes are applied."));
    QCOMPARE(target->getUndoStack()->getCount(), size_t(1));
    QCOMPARE(target->getContainer(PDFContentContainerKey::createForm(uses.front()->getData().xobject)), form);
}

QTEST_MAIN(ContentDisplayTest)

#include "tst_contentdisplaytest.moc"
