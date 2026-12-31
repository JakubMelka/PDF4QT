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

// The shadings of the tile renderer (pdfrastershading.*, pdfrastershadingmesh.*). The expected values are computed here from the formulas of
// ISO 32000-2, 8.7.4.5, for every pixel of a small picture: the color in the center of the pixel, the shape as the area of the painted part.

#include <QtTest>

#include "rastertestpages.h"
#include "rastertestrow.h"

#include "pdfcatalog.h"
#include "pdfcms.h"
#include "pdfcolorspaces.h"
#include "pdfconstants.h"
#include "pdfdocument.h"
#include "pdffont.h"
#include "pdfgraphicskernelmemory.h"
#include "pdfoptionalcontent.h"
#include "pdfrasterdrawlist.h"
#include "pdfrasterscenerecorder.h"
#include "pdfrastershading.h"
#include "pdfrastersink.h"
#include "pdfrastersources.h"
#include "pdfrenderer.h"
#include "pdftilerenderer.h"

#include <QElapsedTimer>

#include <array>
#include <atomic>
#include <cmath>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <random>
#include <thread>
#include <vector>

using namespace pdftest;

/// Shadings with the limits of a test, the rest by the factory of the renderer
class RasterShadingTestFactory : public pdf::PDFRasterSourceFactory
{
public:
    explicit RasterShadingTestFactory(const pdf::PDFRasterShadingLimits& limits) : m_limits(limits) { }

    virtual std::shared_ptr<const pdf::PDFRasterSource> createSource(const Request& request) const override
    {
        // A stencil mask has a source of its own over that of the shading
        const pdf::PDFRasterPaint& paint = request.isStroke ? request.item->strokePaint : request.item->fill;
        return paint.type == pdf::PDFRasterPaint::Type::Shading && request.item->type != pdf::PDFRasterItem::Type::StencilMask ? pdf::PDFRasterShadingFactory::createSource(request, m_limits) : m_factory.createSource(request);
    }
    virtual std::shared_ptr<const pdf::PDFRasterMask> createMask(const MaskRequest& request) const override { return m_factory.createMask(request); }

private:
    pdf::PDFRasterContentFactory m_factory;
    pdf::PDFRasterShadingLimits m_limits;
};

/// Counts the questions and answers yes from the given one
class RasterShadingTestControl : public pdf::PDFOperationControl
{
public:
    explicit RasterShadingTestControl(int allowedCount) : m_allowedCount(allowedCount) { }

    virtual bool isOperationCanceled() const override { return ++m_count > m_allowedCount; }
    int getCount() const { return m_count; }

private:
    int m_allowedCount;
    mutable std::atomic_int m_count = 0;
};

/// Counts the pixels of the drawn tiles by their alpha. It has no picture, so the page can have any size.
class RasterShadingTestCounter : public pdf::PDFRasterSink
{
public:
    virtual qint64 getMemorySize(int tileSize) const override { Q_UNUSED(tileSize); return 0; }
    virtual void addTile(const pdf::PDFRasterTile& tile) override
    {
        for (int y = 0; y < tile.rect.height(); ++y)
        {
            for (int x = 0; x < tile.rect.width(); ++x)
            {
                const float alpha = tile.isEmpty ? 0.0f : tile.alpha[qsizetype(y) * tile.rowLength + x];
                ++(alpha == 1.0f ? fullCount : otherCount);
            }
        }
    }

    qint64 fullCount = 0;
    qint64 otherCount = 0;
};

/// Everything of a page drawn by one test. The page has 200 x 200 units.
class RasterShadingTestPage
{
public:
    using Write = std::function<void(RasterTestPage&)>;

    explicit RasterShadingTestPage(const Write& write, QSize size = QSize(200, 200), int tileSize = 128, const pdf::PDFRasterShadingLimits& limits = pdf::PDFRasterShadingLimits(), const pdf::PDFOperationControl* operationControl = nullptr) :
        m_document(createDocument(write)),
        m_activity(&m_document, pdf::OCUsage::View, nullptr),
        m_factory(limits)
    {
        const pdf::PDFModifiedDocument modifiedDocument(&m_document, &m_activity);
        pdf::PDFFontCache fontCache(pdf::DEFAULT_FONT_CACHE_LIMIT, pdf::DEFAULT_REALIZED_FONT_CACHE_LIMIT);
        fontCache.setDocument(modifiedDocument);
        m_iccProfileCache.setDocument(modifiedDocument);

        const pdf::PDFPage* page = m_document.getCatalog()->getPage(0);
        settings.size = size;
        settings.toDevice = pdf::PDFRenderer::createPagePointToDevicePointMatrix(page, QRectF(QPointF(0, 0), QSizeF(size)));
        settings.tileSize = tileSize;
        settings.cms = pdf::PDFCMSPointer(new pdf::PDFCMSGeneric());
        settings.sourceFactory = &m_factory;
        settings.operationControl = operationControl;
        scene = pdf::PDFRasterSceneRecorder::record(page, &m_document, &fontCache, &m_iccProfileCache, settings.cms.data(), &m_activity, nullptr, &errors);
        drawList = std::make_unique<pdf::PDFRasterDrawList>(*scene, settings);
        errors.append(drawList->getErrors());
    }

    /// Draws the page, or its part. The rest of the values is zero then.
    std::vector<float> draw(const QRect& part = QRect()) const { return draw(*drawList, part); }
    std::vector<float> draw(const pdf::PDFRasterDrawList& list, const QRect& part = QRect()) const
    {
        pdf::PDFRasterFloatSink sink(list);
        pdf::PDFTileRenderer renderer(list, sink);
        renderer.draw(part.isNull() ? QRect(QPoint(0, 0), settings.size) : part);
        return sink.getValues();
    }

    const pdf::PDFDocument& getDocument() const { return m_document; }

    pdf::PDFRasterDrawListSettings settings;
    pdf::PDFRasterScenePointer scene;
    QList<pdf::PDFRenderError> errors;
    std::unique_ptr<pdf::PDFRasterDrawList> drawList;

private:
    static pdf::PDFDocument createDocument(const Write& write)
    {
        RasterTestPage page;
        page.setGroup("/CS /DeviceRGB");
        write(page);
        return page.build();
    }

    pdf::PDFDocument m_document;
    pdf::PDFOptionalContentActivity m_activity;
    pdf::PDFICCProfileCache m_iccProfileCache;
    RasterShadingTestFactory m_factory;
};

/// A picture of 200 x 200 pixels with the coordinates of the page: the pixel [x, y] has the corner (x, y), y goes up. The channels are red, green, blue
/// and the alpha, which is the shape of an opaque shading.
class RasterShadingTestImage
{
public:
    explicit RasterShadingTestImage(const RasterShadingTestPage::Write& write, const pdf::PDFRasterShadingLimits& limits = pdf::PDFRasterShadingLimits())
    {
        const RasterShadingTestPage page(write, QSize(SIZE, SIZE), 128, limits);
        for (const pdf::PDFRenderError& error : page.errors)
        {
            errors << error.message;
        }
        m_values = page.draw();
    }

    static constexpr int SIZE = 200;
    static constexpr int ALPHA = 3;

    double getValue(int x, int y, int channel) const { return double(m_values[(size_t(SIZE - 1 - y) * SIZE + size_t(x)) * 4 + size_t(channel)]); }
    double getAlpha(int x, int y) const { return getValue(x, y, ALPHA); }
    bool isPainted() const
    {
        for (size_t i = ALPHA; i < m_values.size(); i += 4)
        {
            if (m_values[i] != 0.0f)
            {
                return true;
            }
        }
        return false;
    }

    QStringList errors;

private:
    std::vector<float> m_values;
};

class RasterShadingTest : public QObject
{
    Q_OBJECT

private slots:
    // Types 1 to 3
    void axial_data();
    void axial();
    void radial_data();
    void radial();
    void radialEdge();
    void nearlyTouchingCircles_data();
    void nearlyTouchingCircles();
    void functionBased_data();
    void functionBased();
    void functions_data();
    void functions();
    void interpolatedColors_data();
    void interpolatedColors();
    void interpolatedJumps_data();
    void interpolatedJumps();
    void interpolatedPeaks();
    void interpolatedBends_data();
    void interpolatedBends();
    void interpolatedPixels_data();
    void interpolatedPixels();
    void exactColors_data();
    void exactColors();
    void memoryOfInterpolation();
    void budgetOfInterpolation();
    void objectsOfInterpolation();
    void colorSpaces_data();
    void colorSpaces();
    void limitedColors_data();
    void limitedColors();
    void renderingIntent();
    void boundingBox();
    void sidesOfBoundingBox_data();
    void sidesOfBoundingBox();
    void boundingBoxAtCorners_data();
    void boundingBoxAtCorners();
    void background_data();
    void background();
    void sharedEdge();
    void fillAndStroke();

    // Meshes
    void triangles_data();
    void triangles();
    void triangleOrder();
    void functionOfMesh_data();
    void functionOfMesh();
    void latticeWithoutSeams();
    void edgesNearCenters_data();
    void edgesNearCenters();
    void edgeOfMesh();
    void edgeInCenter_data();
    void edgeInCenter();
    void foldEdges_data();
    void foldEdges();
    void oneCurvedSide_data();
    void oneCurvedSide();
    void itemsOfMoreTiles();
    void movedOverTile_data();
    void movedOverTile();
    void flatPatch();
    void curvedPatch();
    void twistedPatch();
    void foldedPatch_data();
    void foldedPatch();
    void symmetricFold();
    void touchedFold_data();
    void touchedFold();
    void touchedClosedPatches_data();
    void touchedClosedPatches();
    void equalV_data();
    void equalV();
    void innerPoints_data();
    void innerPoints();
    void chordsOfCurves_data();
    void chordsOfCurves();
    void dividedLess();
    void cornerColors_data();
    void cornerColors();
    void commonCurve_data();
    void commonCurve();
    void overlappingPatches();
    void largePatch();
    void meshData_data();
    void meshData();

    // The renderer
    void sameBits_data();
    void sameBits();
    void movedSource_data();
    void movedSource();
    void movedEdge();
    void writtenRows_data();
    void writtenRows();
    void memoryOfSources();
    void boundsAndWork();
    void cellsOfPattern_data();
    void cellsOfPattern();
    void groupSpaces_data();
    void groupSpaces();

    // Hostile documents
    void nothingPainted_data();
    void nothingPainted();
    void wrongShadings_data();
    void wrongShadings();
    void missingPattern();
    void limits_data();
    void limits();
    void limitOfTensorPatches();
    void largePage_data();
    void largePage();
    void canceled_data();
    void canceled();
    void budget();
    void hugeCoordinates_data();
    void hugeCoordinates();
    void manyFunctions();

private:
    using Page = RasterShadingTestPage;
    using Image = RasterShadingTestImage;
    using Color = std::vector<double>;

    /// Rows with meshes for the tests with the column "write"
    static void addMeshRows();

    static constexpr int SIZE = Image::SIZE;

    /// The largest error of the interpolated colors of the types 2 and 3 (10.7.3)
    static constexpr double INTERPOLATION_ERROR = 1.0 / 1024.0;

    /// Every color computed exactly, for the tests of the geometry with a smaller tolerance
    static pdf::PDFRasterShadingLimits getExactLimits()
    {
        pdf::PDFRasterShadingLimits limits;
        limits.isInterpolated = false;
        return limits;
    }

    /// The largest difference of two pictures
    static double getDifference(const std::vector<float>& first, const std::vector<float>& second)
    {
        double difference = first.size() == second.size() ? 0.0 : std::numeric_limits<double>::infinity();
        for (size_t i = 0; i < std::min(first.size(), second.size()); ++i)
        {
            // Not a number is not a small difference
            const double value = std::abs(double(first[i]) - double(second[i]));
            difference = value <= difference ? difference : std::isnan(value) ? std::numeric_limits<double>::infinity() : value;
        }
        return difference;
    }

    /// The color of a point of the page, or nothing, where it is not painted
    using Shading = std::function<std::optional<Color>(double x, double y)>;

    /// Compares every pixel: the color with that of the center, if the whole pixel is painted, and the shape with the area of the painted part, by 16 x 16 points
    /// \param tolerance Of the colors
    /// \param shapeTolerance Of the shape in the pixels on the edge
    static QString compare(const Image& image, const Shading& shading, double tolerance, double shapeTolerance = 0.07)
    {
        constexpr int COUNT = 16;
        constexpr int STEP = COUNT - 1;
        if (!image.errors.empty())
        {
            return image.errors.join("; ");
        }
        for (int y = 0; y < SIZE; ++y)
        {
            for (int x = 0; x < SIZE; ++x)
            {
                const double alpha = image.getAlpha(x, y);
                const auto getArea = [&](int step)
                {
                    int count = 0;
                    int pointCount = 0;
                    for (int i = 0; i < COUNT; i += step)
                    {
                        for (int j = 0; j < COUNT; j += step)
                        {
                            count += shading(x + (j + 0.5) / COUNT, y + (i + 0.5) / COUNT) ? 1 : 0;
                            ++pointCount;
                        }
                    }
                    return double(count) / pointCount;
                };

                // Most pixels are whole or empty: the points in the corners are enough for them, if the result is the same
                double area = getArea(STEP);
                if ((area != 0.0 && area != 1.0) || std::abs(alpha - area) > 0.5 * shapeTolerance)
                {
                    area = getArea(1);
                }

                // A thin edge can go between the points of a pixel, that is whole or empty by them
                const bool isEdge = area > 0.0 && area < 1.0;
                if (std::abs(alpha - area) > (isEdge ? shapeTolerance : 0.5 * shapeTolerance))
                {
                    return QString("The shape of the pixel (%1, %2) is %3, expected %4").arg(x).arg(y).arg(alpha).arg(area);
                }
                const std::optional<Color> color = shading(x + 0.5, y + 0.5);
                if (!color || isEdge)
                {
                    continue;
                }
                for (size_t i = 0; i < color->size(); ++i)
                {
                    if (std::abs(image.getValue(x, y, int(i)) - (*color)[i]) > tolerance)
                    {
                        return QString("The component %1 of the pixel (%2, %3) is %4, expected %5").arg(i).arg(x).arg(y).arg(image.getValue(x, y, int(i))).arg((*color)[i]);
                    }
                }
            }
        }
        return QString();
    }

    /// The color of the exponential function { 1, 0.2, 0 } -> { 0, 0.8, 1 } with the exponent 2
    static Color getGradient(double t) { return { 1.0 - t * t, 0.2 + 0.6 * t * t, t * t }; }
    static QByteArray getGradientFunction() { return " /Function " + RasterTestPage::createExponentialFunction({ 1.0, 0.2, 0.0 }, { 0.0, 0.8, 1.0 }, 2.0); }

    static QByteArray getExtend(int extend) { return QByteArray(" /Extend [") + ((extend & 1) ? "true " : "false ") + ((extend & 2) ? "true]" : "false]"); }

    /// A matrix that turns and skews the space of the shading
    static QTransform getTurnedMatrix() { return QTransform(0.8, 0.6, -0.5, 0.75, 30, -10); }

    static QByteArray getMatrixEntry(const QTransform& matrix) { return " /Matrix [" + RasterTestPage::numbers({ matrix.m11(), matrix.m12(), matrix.m21(), matrix.m22(), matrix.dx(), matrix.dy() }) + "]"; }

    static double cross(const QPointF& a, const QPointF& b, const QPointF& c) { return (b.x() - a.x()) * (c.y() - a.y()) - (b.y() - a.y()) * (c.x() - a.x()); }

    /// The weights of the vertices of a triangle in a point, or nothing outside of it
    static std::optional<std::array<double, 3>> getWeights(const std::array<QPointF, 3>& triangle, const QPointF& point)
    {
        const double area = cross(triangle[0], triangle[1], triangle[2]);
        const std::array<double, 3> weights = { cross(triangle[1], triangle[2], point) / area, cross(triangle[2], triangle[0], point) / area, cross(triangle[0], triangle[1], point) / area };
        return weights[0] >= 0.0 && weights[1] >= 0.0 && weights[2] >= 0.0 ? std::optional(weights) : std::nullopt;
    }

    static Color mix(const std::vector<Color>& colors, const std::vector<double>& weights)
    {
        Color result(colors.front().size(), 0.0);
        for (size_t i = 0; i < colors.size(); ++i)
        {
            for (size_t j = 0; j < result.size(); ++j)
            {
                result[j] += colors[i][j] * weights[i];
            }
        }
        return result;
    }

    /// The bilinear color of a patch, the corners in the order of the data: (u, v) = (0, 0), (0, 1), (1, 1), (1, 0)
    static Color getPatchColor(const std::vector<Color>& colors, double u, double v) { return mix(colors, { (1.0 - u) * (1.0 - v), (1.0 - u) * v, u * v, u * (1.0 - v) }); }

    static const std::vector<Color>& getCornerColors()
    {
        static const std::vector<Color> colors = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 }, { 1, 1, 0 } };
        return colors;
    }

    /// The 12 points of a Coons patch with the straight edges between the corners
    static std::vector<QPointF> getStraightPoints(const std::array<QPointF, 4>& corners)
    {
        std::vector<QPointF> points;
        for (size_t i = 0; i < corners.size(); ++i)
        {
            const QPointF& begin = corners[i];
            const QPointF& end = corners[(i + 1) % corners.size()];
            points.insert(points.end(), { begin, begin + (end - begin) / 3.0, begin + (end - begin) * 2.0 / 3.0 });
        }
        return points;
    }

    static void addPatch(RasterTestMeshData& mesh, const std::vector<QPointF>& points, const std::vector<Color>& colors)
    {
        mesh.addFlag(0);
        for (const QPointF& point : points)
        {
            mesh.addPoint(point);
        }
        for (const Color& color : colors)
        {
            mesh.addColor(color);
        }
    }

    /// The points of a tensor-product patch in the order of the data (8.7.4.5.8)
    static std::vector<QPointF> getTensorPoints(const std::function<QPointF(int column, int row)>& getPoint)
    {
        constexpr std::array<std::pair<int, int>, 16> ORDER = { { { 0, 0 }, { 0, 1 }, { 0, 2 }, { 0, 3 }, { 1, 3 }, { 2, 3 }, { 3, 3 }, { 3, 2 }, { 3, 1 }, { 3, 0 }, { 2, 0 }, { 1, 0 }, { 1, 1 }, { 1, 2 }, { 2, 2 }, { 2, 1 } } };
        std::vector<QPointF> points;
        for (const auto& [column, row] : ORDER)
        {
            points.push_back(getPoint(column, row));
        }
        return points;
    }

    static double bernstein(const std::array<double, 4>& values, double t)
    {
        const double s = 1.0 - t;
        return values[0] * s * s * s + values[1] * 3.0 * t * s * s + values[2] * 3.0 * t * t * s + values[3] * t * t * t;
    }

    /// The largest t with f(t) = value, or nothing
    static std::optional<double> solveLargest(const std::array<double, 4>& values, double value)
    {
        constexpr int STEPS = 400;
        for (int i = STEPS; i > 0; --i)
        {
            double low = double(i - 1) / STEPS;
            double high = double(i) / STEPS;
            const bool isHighAbove = bernstein(values, high) >= value;
            if ((bernstein(values, low) >= value) == isHighAbove)
            {
                continue;
            }
            for (int step = 0; step < 40; ++step)
            {
                const double middle = 0.5 * (low + high);
                ((bernstein(values, middle) >= value) == isHighAbove ? high : low) = middle;
            }
            return 0.5 * (low + high);
        }
        return std::nullopt;
    }

    /// Pixels in a row of the result of getSourceRows, and its rows
    static constexpr int SOURCE_ROWS = 64;

    /// Returns the shape and the colors of the rows of a source in RGB. What the source does not write, is not a number, and so is the whole shape, if the source writes
    /// behind its last row.
    static RasterTestRow getSourceRows(const Page& page, int sourceIndex, const QPointF& offset, const QPoint& corner)
    {
        constexpr size_t PIXEL_COUNT = size_t(SOURCE_ROWS) * size_t(SOURCE_ROWS);
        pdf::PDFRasterFloatSink sink(*page.drawList);
        pdf::PDFTileRenderer renderer(*page.drawList, sink);
        RasterTestRow values(4 * PIXEL_COUNT);
        std::array<float*, pdf::PDFRasterComponents::MAXIMUM> colors = { values.data() + PIXEL_COUNT, values.data() + 2 * PIXEL_COUNT, values.data() + 3 * PIXEL_COUNT };
        pdf::PDFRasterSource::Rows rows;

        // The shape has one more row, which must stay as it is
        RasterTestRow shape(PIXEL_COUNT + SOURCE_ROWS);
        rows.shape = shape.data();
        rows.colors = colors.data();
        rows.area = QRect(corner, QSize(SOURCE_ROWS, SOURCE_ROWS));
        rows.rowLength = SOURCE_ROWS;
        rows.offset = offset;

        // What the source does not write, is not a number
        constexpr float NOT_WRITTEN = std::numeric_limits<float>::quiet_NaN();
        std::fill(values.begin(), values.end(), NOT_WRITTEN);
        std::fill(shape.begin(), shape.end(), NOT_WRITTEN);
        pdf::PDFGraphicsKernelMemory& memory = renderer.getMemory();
        const pdf::PDFGraphicsKernelMemory::Mark mark = memory.getMark();
        const size_t freeCount = size_t(memory.getSize() - mark) / sizeof(float);
        std::fill_n(memory.takeFloats(freeCount), freeCount, NOT_WRITTEN);
        memory.release(mark);
        page.drawList->getSource(sourceIndex).getRows(rows, renderer);
        if (std::all_of(shape.cbegin() + PIXEL_COUNT, shape.cend(), [](float value) { return std::isnan(value); }))
        {
            std::copy_n(shape.cbegin(), PIXEL_COUNT, values.begin());
        }
        return values;
    }

    static Page::Write writeMesh(const QByteArray& entries, const RasterTestMeshData& mesh, int componentCount, bool isFlag = true)
    {
        return [entries, mesh, componentCount, isFlag](RasterTestPage& page) { page.add(page.addMeshShading(entries, mesh, componentCount, isFlag) + " sh"); };
    }

    /// Bits written one after another
    class Bits
    {
    public:
        Bits& add(quint64 value, int count)
        {
            for (int i = count - 1; i >= 0; --i)
            {
                if (m_count % 8 == 0)
                {
                    m_data.append(char(0));
                }
                m_data.back() = char(uchar(m_data.back()) | (((value >> i) & 1) << (7 - m_count % 8)));
                ++m_count;
            }
            return *this;
        }

        Bits& align()
        {
            m_count = 8 * m_data.size();
            return *this;
        }

        const QByteArray& getData() const { return m_data; }

    private:
        QByteArray m_data;
        qsizetype m_count = 0;
    };
};

Q_DECLARE_METATYPE(RasterShadingTestPage::Write)

// ---------------------------------------------------------------------------------------------------------------------
//  Types 1 to 3
// ---------------------------------------------------------------------------------------------------------------------

void RasterShadingTest::axial_data()
{
    QTest::addColumn<QPointF>("start");
    QTest::addColumn<QPointF>("end");
    QTest::addColumn<int>("extend");
    QTest::addColumn<QTransform>("matrix");
    const std::vector<std::tuple<const char*, QPointF, QPointF>> axes = { { "horizontal", QPointF(40.25, 10), QPointF(150.5, 10) }, { "vertical", QPointF(3, 30.75), QPointF(3, 160.125) }, { "down", QPointF(3, 160.125), QPointF(3, 30.75) },
                                                                          { "slanted", QPointF(60, 50), QPointF(120, 140) }, { "short", QPointF(100, 100), QPointF(101, 100.5) }, { "over the page", QPointF(-50, -20), QPointF(260, 250) } };
    for (const auto& [name, start, end] : axes)
    {
        for (int extend = 0; extend < 4; ++extend)
        {
            QTest::addRow("%s, extend %d", name, extend) << start << end << extend << QTransform();
        }
        QTest::addRow("%s, turned", name) << start << end << 0 << getTurnedMatrix();
    }

    // An axis under a half of a unit is extended as any other one, and with a length of one pixel its two sides are in one row or in one column
    QTest::newRow("very short, extend 1") << QPointF(100, 100) << QPointF(100.25, 100.125) << 1 << QTransform();
    QTest::newRow("very short, extend 2") << QPointF(100, 100) << QPointF(100.25, 100.125) << 2 << QTransform();
    for (const int extend : { 0, 3 })
    {
        QTest::addRow("one pixel up, extend %d", extend) << QPointF(3, 100) << QPointF(3, 101) << extend << QTransform();
        QTest::addRow("one pixel down, extend %d", extend) << QPointF(3, 101) << QPointF(3, 100) << extend << QTransform();
        QTest::addRow("one pixel right, extend %d", extend) << QPointF(100, 3) << QPointF(101, 3) << extend << QTransform();
        QTest::addRow("one pixel left, extend %d", extend) << QPointF(101, 3) << QPointF(100, 3) << extend << QTransform();
    }

    // A small shading far from the page, whose extended strip ends in the middle of the page: the origin of its space, the axis, or both are far
    for (const auto& [origin, start] : { std::pair(QPointF(-2000, 0), QPointF(0, 0)), std::pair(QPointF(0, -2000), QPointF(0, 0)), std::pair(QPointF(0, 0), QPointF(2000, 0)), std::pair(QPointF(0, 0), QPointF(0, 2000)),
                                         std::pair(QPointF(-1000, 0), QPointF(-1000, 0)), std::pair(QPointF(0, -1000), QPointF(0, -1000)) })
    {
        // The axis goes across the way to the page
        const QPointF axis = origin.x() != 0.0 || start.x() != 0.0 ? QPointF(0, 10) : QPointF(10, 0);
        QTest::addRow("far, origin (%.0f, %.0f), start (%.0f, %.0f)", origin.x(), origin.y(), start.x(), start.y()) << start + 10.0 * axis << start + 11.0 * axis << 2 << QTransform::fromTranslate(origin.x(), origin.y());
    }
}

void RasterShadingTest::axial()
{
    // 8.7.4.5.3: t is the projection to the axis, and the function gets it in /Domain
    QFETCH(QPointF, start);
    QFETCH(QPointF, end);
    QFETCH(int, extend);
    QFETCH(QTransform, matrix);

    const QTransform inverse = matrix.inverted();
    const QByteArray entries = "/ShadingType 2 /ColorSpace /DeviceRGB /Domain [3 5] /Coords [" + RasterTestPage::numbers({ start.x(), start.y(), end.x(), end.y() }) + "]" + getExtend(extend) +
                               " /Function << /FunctionType 3 /Domain [3 5] /Bounds [] /Encode [0 1] /Functions [" + RasterTestPage::createExponentialFunction({ 1.0, 0.2, 0.0 }, { 0.0, 0.8, 1.0 }, 2.0) + "] >>";
    const Page::Write write = [&](RasterTestPage& page) { page.add(RasterTestPage::concat(matrix) + page.addShading(entries) + " sh"); };
    const Image image(write, getExactLimits());
    const QPointF axis = end - start;
    const Shading shading = [&](double x, double y) -> std::optional<Color>
    {
        const double s = QPointF::dotProduct(inverse.map(QPointF(x, y)) - start, axis) / QPointF::dotProduct(axis, axis);
        if ((s < 0.0 && !(extend & 1)) || (s > 1.0 && !(extend & 2)))
        {
            return std::nullopt;
        }
        return getGradient(std::clamp(s, 0.0, 1.0));
    };
    for (const QString& failure : { compare(image, shading, 1.0e-5), compare(Image(write), shading, INTERPOLATION_ERROR) })
    {
        QVERIFY2(failure.isEmpty(), qPrintable(failure));
    }

    // The exact area on the ends, not that of the points: 40.25 and 150.5
    if (matrix.isIdentity() && extend == 0 && start.x() == 40.25)
    {
        QVERIFY(std::abs(image.getAlpha(40, 100) - 0.75) < 1.0e-6 && std::abs(image.getAlpha(150, 100) - 0.5) < 1.0e-6);

        // The color there is that of the end, or of the center, if it is painted
        const double t = (40.5 - 40.25) / 110.25;
        QVERIFY(std::abs(image.getValue(40, 100, 0) - (1.0 - t * t)) < 1.0e-6);
        QVERIFY(std::abs(image.getValue(150, 100, 2) - 1.0) < 1.0e-6);
    }
}

void RasterShadingTest::radial_data()
{
    QTest::addColumn<QList<double>>("coordinates");
    QTest::addColumn<QTransform>("matrix");
    const std::vector<std::pair<const char*, QList<double>>> circles = {
        { "concentric", { 100, 100, 20.5, 100, 100, 70 } }, { "concentric, shrinking", { 100, 100, 70, 100, 100, 20.5 } }, { "from a point", { 100, 100, 0, 100, 100, 70 } }, { "to a point", { 110, 90, 60, 100, 100, 0 } },
        { "nested", { 90, 100, 15, 100, 105, 70 } }, { "nested, shrinking", { 100, 105, 70, 90, 100, 15 } }, { "crossing", { 80, 100, 40, 120, 110, 50 } }, { "disjoint", { 50, 60, 15, 140, 130, 30 } },
        { "disjoint, shrinking", { 140, 130, 30, 50, 60, 15 } }, { "cone to a point", { 50, 60, 0, 140, 130, 30 } }, { "equal", { 60, 70, 25, 130, 110, 25 } }, { "equal, crossing", { 90, 70, 25, 110, 80, 25 } },
        { "touching inside", { 80, 100, 30, 110, 100, 60 } }, { "nearly touching", { 80, 100, 30, 110.05, 100, 60 } },
        // The circle with the zero radius is far behind the page
        { "nearly equal, 51", { 60, 60, 50, 120, 110, 51 } }, { "nearly equal, 50.05", { 60, 60, 50, 120, 110, 50.05 } }, { "nearly equal, 50.000001", { 60, 60, 50, 120, 110, 50.000001 } },
        { "nearly equal, shrinking", { 120, 110, 50.5, 60, 60, 50 } }, { "nearly equal, shrinking from 50.000001", { 120, 110, 50.000001, 60, 60, 50 } }, { "nearly touching, shrinking", { 110.05, 100, 60, 80, 100, 30 } }, { "nearly equal, 55", { 60, 60, 50, 120, 110, 55 } } };
    for (const auto& [name, coordinates] : circles)
    {
        for (int extend = 0; extend < 4; ++extend)
        {
            QTest::addRow("%s, extend %d", name, extend) << (QList<double>(coordinates) << extend) << QTransform();
        }
        QTest::addRow("%s, turned", name) << (QList<double>(coordinates) << 0) << getTurnedMatrix();
    }

    // Circles that touch each other from inside up to the rounding of the producers
    for (const double difference : { 0.0, 1.0e-12, -1.0e-12, 1.0e-7, -1.0e-7, 4.0e-5, -4.0e-5 })
    {
        for (const int extend : { 0, 1, 2 })
        {
            QTest::addRow("touching inside, difference %g, extend %d", difference, extend) << QList<double>{ 80, 90, 20, 110, 130, 70 + difference, double(extend) } << QTransform();
        }
    }
    QTest::newRow("touching inside, rounded cosine over 1") << QList<double>{ 118.366, 180.352, 17.833, 155.671, 269.884, 114.826, 0 } << QTransform();
    QTest::newRow("touching inside, rounded cosine under -1") << QList<double>{ 142.35, 110.56, 41.83, 145.15, 117.28, 49.11, 0 } << QTransform();
    QTest::newRow("touching inside, extended from a corner of the page") << QList<double>{ 20, 20, 30, 50, 60, 80, 2 } << QTransform();
    for (const int extend : { 0, 2 })
    {
        QTest::addRow("small unit, extend %d", extend) << QList<double>{ 1, 1, 0.2, 1.5, 1.2, 0.5, double(extend) } << QTransform::fromScale(80, 80);
    }
    QTest::newRow("equal, very short axis") << QList<double>{ 100, 100, 30, 100.25, 100.125, 30, 3 } << QTransform();
    QTest::newRow("large circles") << QList<double>{ 100, -1400, 1480, 100, -1400, 1510, 0 } << QTransform();

    // One of the circles is far from the page or from the origin of the space
    QTest::newRow("nested, far from the origin") << QList<double>{ 410, 400, 5, 415, 400, 60, 2 } << QTransform::fromTranslate(-310, -300);
    QTest::newRow("nested, the small circle is far") << QList<double>{ 1000, 0, 1100, 0, 0, 20, 1 } << QTransform::fromTranslate(-900, 100);
    QTest::newRow("cone from a far circle") << QList<double>{ -3000, 100, 10, 100, 100, 20, 2 } << QTransform();
}

void RasterShadingTest::radial()
{
    // 8.7.4.5.4: the circle with the center c0 + s (c1 - c0) and the radius r0 + s (r1 - r0) >= 0, the largest s wins
    QFETCH(QList<double>, coordinates);
    QFETCH(QTransform, matrix);
    const int extend = int(coordinates.takeLast());
    const QTransform inverse = matrix.inverted();
    const QByteArray entries = "/ShadingType 3 /ColorSpace /DeviceRGB /Coords [" + RasterTestPage::numbers(std::vector<double>(coordinates.cbegin(), coordinates.cend())) + "]" + getExtend(extend) + getGradientFunction();
    const Page::Write write = [&](RasterTestPage& page) { page.add(RasterTestPage::concat(matrix) + page.addShading(entries) + " sh"); };

    const double dx = coordinates[3] - coordinates[0];
    const double dy = coordinates[4] - coordinates[1];
    const double r0 = coordinates[2];
    const double dr = coordinates[5] - r0;
    const Shading shading = [&](double pageX, double pageY) -> std::optional<Color>
    {
        // |p - s d| = r0 + s dr, so a s^2 - 2 b s + c = 0
        const QPointF point = inverse.map(QPointF(pageX, pageY));
        const double x = point.x() - coordinates[0];
        const double y = point.y() - coordinates[1];
        const double a = dx * dx + dy * dy - dr * dr;
        const double b = x * dx + y * dy + r0 * dr;
        const double c = x * x + y * y - r0 * r0;

        // The roots are q / a and c / q. When the circles nearly touch each other, the first one is a circle larger than any page, and it is not painted.
        const double discriminant = b * b - a * c;
        const double q = b + std::copysign(std::sqrt(std::max(discriminant, 0.0)), b);
        std::vector<double> roots;
        if (std::abs(a) <= 1.0e-6 * (dx * dx + dy * dy + dr * dr))
        {
            roots = { c / q };
        }
        else
        {
            roots = { std::max(q / a, c / q), std::min(q / a, c / q) };
        }
        if (discriminant < 0.0 && a > 0.0)
        {
            return std::nullopt;
        }
        for (const double s : roots)
        {
            if (r0 + s * dr >= 0.0 && (s >= 0.0 || (extend & 1)) && (s <= 1.0 || (extend & 2)))
            {
                return getGradient(std::clamp(s, 0.0, 1.0));
            }
        }
        return std::nullopt;
    };
    for (const QString& failure : { compare(Image(write, getExactLimits()), shading, 2.0e-5, 0.1), compare(Image(write), shading, INTERPOLATION_ERROR, 0.1) })
    {
        QVERIFY2(failure.isEmpty(), qPrintable(failure));
    }
}

void RasterShadingTest::radialEdge()
{
    // A pixel whose center is not painted has the color of the nearest painted point: a ring of 4 pixels from the radius 40, so each pixel is a quarter of the parameter
    const Image image([](RasterTestPage& page) { page.add(page.addShading("/ShadingType 3 /ColorSpace /DeviceRGB /Coords [100 100 40 100 100 44]" + getGradientFunction()) + " sh"); });
    QVERIFY(image.errors.isEmpty());
    int outerCount = 0;
    int innerCount = 0;
    for (int y = 0; y < SIZE; ++y)
    {
        for (int x = 0; x < SIZE; ++x)
        {
            const double radius = std::hypot(x + 0.5 - 100.0, y + 0.5 - 100.0);
            if (image.getAlpha(x, y) > 0.0 && (radius > 44.0 || radius < 40.0))
            {
                // The points tried in the pixel are 1/8 from each other, so the parameter is at most 1/8 * sqrt(2) / 4 from that of the edge
                const double parameter = std::sqrt(image.getValue(x, y, 2));
                QVERIFY(radius > 44.0 ? parameter > 0.95 : parameter < 0.05);
                ++(radius > 44.0 ? outerCount : innerCount);
            }
        }
    }
    QVERIFY(outerCount > 50 && innerCount > 50);

    // Without a painted point there is no color, so the pixel is not painted at all: the circle takes 0.03 of its width
    const Image thin([](RasterTestPage& page) { page.add(page.addShading("/ShadingType 3 /ColorSpace /DeviceRGB /Coords [100 100 0 100 100 50.03]" + getGradientFunction()) + " sh"); });
    QCOMPARE(thin.getAlpha(150, 100), 0.0);
    QCOMPARE(thin.getAlpha(149, 100), 1.0);
}

void RasterShadingTest::nearlyTouchingCircles_data()
{
    // The first circle, the larger one, and their distance from the origin of the page
    QTest::addColumn<QList<double>>("circles");
    QTest::addColumn<double>("shift");
    for (const double difference : { 0.0001, 0.00002, 0.0 })
    {
        QTest::addRow("difference %.6f", difference) << QList<double>{ 40, 45, 10, 55, 65, 35 - difference } << 0.0;
    }
    QTest::newRow("from a point") << QList<double>{ 40, 45, 0, 55, 65, 24.99998 } << 0.0;
    QTest::newRow("far from the origin") << QList<double>{ 40, 45, 10, 55, 65, 34.99998 } << 100000.0;
    QTest::newRow("other direction") << QList<double>{ 150, 120, 20, 130, 120, 39.99998 } << 0.0;
}

void RasterShadingTest::nearlyTouchingCircles()
{
    // The extended circles (8.7.4.5.4) go on between two lines, which touch all of them and cross each other in the circle with the zero radius. The circles touch each other nearly
    // from inside, so the angle between the lines is nearly 180 degrees, but not in the pixels of a large picture.
    QFETCH(QList<double>, circles);
    QFETCH(double, shift);
    const QPointF center(circles[0], circles[1]);
    const QPointF axis = QPointF(circles[3], circles[4]) - center;
    const double radius = circles[2];
    const double growth = circles[5] - radius;
    const double length = std::hypot(axis.x(), axis.y());
    const QPointF direction = axis / length;

    // The distance of a point from the nearer line, positive between the lines: it has a part in the direction of the axis and a part across it
    const QPointF apex = center - radius / growth * axis;
    const double sine = growth / length;
    const double cosine = std::sqrt((length - growth) * (length + growth)) / length;
    const auto getDistance = [&](double x, double y)
    {
        const QPointF point = QPointF(x, y) - apex;
        const double along = QPointF::dotProduct(point, direction);
        const double across = std::abs(point.x() * direction.y() - point.y() * direction.x());
        return along * sine - across * cosine;
    };

    constexpr int LARGE_SIZE = 1600;
    constexpr double SCALE = double(SIZE) / LARGE_SIZE;
    const std::vector<double> first = { center.x() + shift, center.y() + shift, radius };
    const std::vector<double> last = { circles[3] + shift, circles[4] + shift, circles[5] };
    for (const bool isReversed : { false, true })
    {
        const Page page([&](RasterTestPage& p)
        {
            p.add(RasterTestPage::concat(QTransform::fromTranslate(-shift, -shift)) +
                  p.addShading("/ShadingType 3 /ColorSpace /DeviceRGB /Coords [" + RasterTestPage::numbers(isReversed ? last : first) + " " + RasterTestPage::numbers(isReversed ? first : last) + "]" + getExtend(isReversed ? 1 : 2) + getGradientFunction()) + " sh");
        }, QSize(LARGE_SIZE, LARGE_SIZE));
        QVERIFY(page.errors.empty());
        const std::vector<float> values = page.draw();
        int edgeCount = 0;
        for (int y = 0; y < LARGE_SIZE; ++y)
        {
            for (int x = 0; x < LARGE_SIZE; ++x)
            {
                // Nothing is said here about the inside of the first circle and about its edge
                const double pageX = x * SCALE;
                const double pageY = SIZE - (y + 1) * SCALE;
                const QPointF fromCenter(pageX - center.x(), pageY - center.y());
                if (QPointF::dotProduct(fromCenter, fromCenter) < (radius + 0.5) * (radius + 0.5))
                {
                    continue;
                }
                const double distance = getDistance(pageX + 0.5 * SCALE, pageY + 0.5 * SCALE);
                double expected = distance > 0.0 ? 1.0 : 0.0;
                if (std::abs(distance) < SCALE)
                {
                    constexpr int COUNT = 16;
                    int count = 0;
                    for (int i = 0; i < COUNT * COUNT; ++i)
                    {
                        count += getDistance(pageX + (i % COUNT + 0.5) / COUNT * SCALE, pageY + (i / COUNT + 0.5) / COUNT * SCALE) > 0.0 ? 1 : 0;
                    }
                    expected = double(count) / (COUNT * COUNT);
                    ++edgeCount;
                }

                // A painted part thinner than 1/16 of a pixel can be left out, because no parameter is found for it
                const double alpha = double(values[(size_t(y) * LARGE_SIZE + size_t(x)) * 4 + 3]);
                if (std::abs(alpha - expected) > 0.08)
                {
                    QFAIL(qPrintable(QString("(%1, %2): %3, expected %4").arg(x).arg(y).arg(alpha).arg(expected)));
                }
            }
        }
        QVERIFY(edgeCount > 200);
    }
}

void RasterShadingTest::functionBased_data()
{
    QTest::addColumn<QTransform>("matrix");
    QTest::addColumn<QRectF>("domain");
    QTest::newRow("plain") << QTransform() << QRectF(20.25, 30.5, 100, 120);
    QTest::newRow("unit square") << QTransform(120, 0, 0, 90, 30.5, 40) << QRectF(0, 0, 1, 1);
    QTest::newRow("turned") << QTransform(80, 60, -50, 70, 80, 20) << QRectF(-0.25, 0.25, 1, 1);
    QTest::newRow("mirrored") << QTransform(-100, 0, 0, 90, 150, 40) << QRectF(0, 0, 1, 1);
    QTest::newRow("over the page") << QTransform(400, 100, -100, 400, -100, -100) << QRectF(0, 0, 1, 1);
}

void RasterShadingTest::functionBased()
{
    // 8.7.4.5.2: the color of the point (x, y) of the domain, red = the position in x, green = that in y, blue = their product
    QFETCH(QTransform, matrix);
    QFETCH(QRectF, domain);

    const QTransform inverse = matrix.inverted();
    const QByteArray program = "{ " + RasterTestPage::number(domain.top()) + " sub " + RasterTestPage::number(domain.height()) + " div exch " + RasterTestPage::number(domain.left()) + " sub " + RasterTestPage::number(domain.width()) +
                               " div exch 2 copy mul }";
    const QByteArray domainText = RasterTestPage::numbers({ domain.left(), domain.right(), domain.top(), domain.bottom() });
    const Image image([&](RasterTestPage& page)
    {
        page.add(page.addShading("/ShadingType 1 /ColorSpace /DeviceRGB /Domain [" + domainText + "]" + getMatrixEntry(matrix) + " /Function " +
                                 page.addStream("/FunctionType 4 /Domain [" + domainText + "] /Range [0 1 0 1 0 1]", program)) + " sh");
    });
    const QString failure = compare(image, [&](double x, double y) -> std::optional<Color>
    {
        const QPointF point = inverse.map(QPointF(x, y));
        const double u = (point.x() - domain.left()) / domain.width();
        const double v = (point.y() - domain.top()) / domain.height();
        return u >= 0.0 && u <= 1.0 && v >= 0.0 && v <= 1.0 ? std::optional(Color{ u, v, u * v }) : std::nullopt;
    }, 2.0e-5);
    QVERIFY2(failure.isEmpty(), qPrintable(failure));
}

void RasterShadingTest::functions_data()
{
    // All of them along the page: t = x / 200
    QTest::addColumn<QByteArray>("functions");
    QTest::addColumn<int>("index");
    const QByteArray red = RasterTestPage::createExponentialFunction({ 0.25 }, { 1.0 });
    const QByteArray green = RasterTestPage::createExponentialFunction({ 1.0 }, { 0.0 }, 3.0);
    const QByteArray blue = RasterTestPage::createExponentialFunction({ -1.0 }, { 2.0 });
    QTest::newRow("three functions") << "[" + red + green + blue + "]" << 0;
    QTest::newRow("stitching") << "<< /FunctionType 3 /Domain [0 1] /Bounds [0.25 0.5] /Encode [0 1 1 0 0 1] /Functions [" + RasterTestPage::createExponentialFunction({ 0, 0, 0 }, { 1, 0.5, 0 }) +
                                          RasterTestPage::createExponentialFunction({ 0, 1, 0 }, { 1, 0, 1 }) + RasterTestPage::createExponentialFunction({ 1, 0, 0 }, { 0, 0, 1 }, 2.0) + "] >>" << 1;
    QTest::newRow("sampled") << QByteArray() << 2;
    QTest::newRow("PostScript") << QByteArray() << 3;
}

void RasterShadingTest::functions()
{
    // One function with three outputs or three functions with one, each kind of them. A value out of the range of the color is adjusted (Table 79).
    QFETCH(QByteArray, functions);
    QFETCH(int, index);
    const Image image([&](RasterTestPage& page)
    {
        QByteArray text = functions;
        if (index == 2)
        {
            // Three samples of three components, linear between them (7.10.2)
            text = page.addStream("/FunctionType 0 /Domain [0 1] /Range [0 1 0 1 0 1] /Size [3] /BitsPerSample 8", QByteArray("\x00\xff\x33\xff\x00\x33\x00\x33\xff", 9));
        }
        else if (index == 3)
        {
            text = page.addStream("/FunctionType 4 /Domain [0 1] /Range [0 1 0 1 0 1]", "{ dup 0.5 gt { 1 exch sub 0 1 } { 2 mul 1 0 } ifelse }");
        }
        page.add(page.addShading("/ShadingType 2 /ColorSpace /DeviceRGB /Coords [0 0 200 0] /Function " + text) + " sh");
    });
    const QString failure = compare(image, [index](double x, double) -> std::optional<Color>
    {
        const double t = x / 200.0;
        switch (index)
        {
            case 0:
                return Color{ 0.25 + 0.75 * t, 1.0 - t * t * t, std::clamp(3.0 * t - 1.0, 0.0, 1.0) };
            case 1:
            {
                if (t < 0.25)
                {
                    return Color{ 4.0 * t, 2.0 * t, 0.0 };
                }
                if (t < 0.5)
                {
                    const double part = 1.0 - (t - 0.25) / 0.25;
                    return Color{ part, 1.0 - part, part };
                }
                const double part = std::pow((t - 0.5) / 0.5, 2.0);
                return Color{ 1.0 - part, 0.0, part };
            }
            case 2:
            {
                const double part = t < 0.5 ? 2.0 * t : 2.0 * t - 1.0;
                return t < 0.5 ? Color{ part, 1.0 - part, 0.2 } : Color{ 1.0 - part, 0.2 * part, 0.2 + 0.8 * part };
            }
            default:
                return t > 0.5 ? Color{ 1.0 - t, 0.0, 1.0 } : Color{ 2.0 * t, 1.0, 0.0 };
        }
    }, 1.0e-5);
    QVERIFY2(failure.isEmpty(), qPrintable(failure));
}

void RasterShadingTest::interpolatedColors_data()
{
    QTest::addColumn<int>("space");
    QTest::addColumn<int>("group");
    static const char* const spaces[] = { "gray", "RGB", "CMYK", "Lab", "ICC RGB", "Separation", "DeviceN" };
    static const char* const groups[] = { "gray", "RGB", "CMYK", "ICC RGB", "ICC CMYK" };
    for (int space = 0; space < 7; ++space)
    {
        for (int group = 0; group < 5; ++group)
        {
            QTest::addRow("%s in %s", spaces[space], groups[group]) << space << group;
        }
    }
}

void RasterShadingTest::interpolatedColors()
{
    // The colors of the types 2 and 3 are linear between exact ones (10.7.3), the error of every component of every pixel is at most 1 / 1024
    QFETCH(int, space);
    QFETCH(int, group);
    std::mt19937 random(uint(100 * space + group));
    const auto getRandom = [&random](double minimum, double maximum) { return minimum + (maximum - minimum) * double(random() % 100001) / 100000.0; };

    // The range of each component of the color space
    const std::pair<double, double> unit(0.0, 1.0);
    std::vector<std::pair<double, double>> ranges(size_t(std::array{ 1, 3, 4, 3, 3, 1, 4 }[size_t(space)]), unit);
    if (space == 3)
    {
        ranges = { { 0.0, 100.0 }, { -100.0, 100.0 }, { -100.0, 100.0 } };
    }

    // A component of a color, also a bit out of its range
    const auto getColor = [&]()
    {
        std::vector<double> color;
        for (const auto& [minimum, maximum] : ranges)
        {
            color.push_back(minimum + (maximum - minimum) * getRandom(-0.2, 1.2));
        }
        return color;
    };
    const auto getExponential = [&]()
    {
        constexpr std::array EXPONENTS = { 1.0, 0.5, 2.2, 6.0 };
        return RasterTestPage::createExponentialFunction(getColor(), getColor(), EXPONENTS[random() % EXPONENTS.size()]);
    };
    const auto createFunction = [&](RasterTestPage& page, int kind) -> QByteArray
    {
        QByteArray range = " /Range [";
        for (const auto& [minimum, maximum] : ranges)
        {
            range += RasterTestPage::numbers({ minimum, maximum }) + " ";
        }
        range += "]";
        switch (kind)
        {
            case 0:
                return getExponential();
            case 1:
            {
                std::vector<double> bounds = { getRandom(0.05, 0.95), getRandom(0.05, 0.95), getRandom(0.05, 0.95) };
                std::sort(bounds.begin(), bounds.end());
                return "<< /FunctionType 3 /Domain [0 1] /Bounds [" + RasterTestPage::numbers(bounds) + "] /Encode [0 1 1 0 0.2 0.7 0 1] /Functions [" + getExponential() + getExponential() + getExponential() + getExponential() + "] >>";
            }
            case 2:
            {
                const size_t size = 2 + random() % 30;
                QByteArray samples;
                for (size_t i = 0; i < size * ranges.size(); ++i)
                {
                    samples.append(char(random() % 256));
                }
                return page.addStream("/FunctionType 0 /Domain [0 1] /BitsPerSample 8 /Size [" + QByteArray::number(qulonglong(size)) + "]" + range, samples);
            }
            case 3:
            case 4:
            {
                // Waves, the second kind has a jump too
                QByteArray program = "{ ";
                for (const std::vector<double> middle = getColor(); const double value : middle)
                {
                    program += "dup " + RasterTestPage::number(getRandom(50.0, 2500.0)) + " mul sin " + RasterTestPage::number(space == 3 ? 40.0 : 0.4) + " mul " + RasterTestPage::number(value) + " add ";
                    if (kind == 4)
                    {
                        program += "1 index " + RasterTestPage::number(getRandom(0.0, 1.0)) + " gt { neg } if ";
                    }
                    program += "exch ";
                }
                return page.addStream("/FunctionType 4 /Domain [0 1]" + range, program + "pop }");
            }
            default:
            {
                // One function for each component
                QByteArray result = "[";
                for (size_t i = 0; i < ranges.size(); ++i)
                {
                    result += RasterTestPage::createExponentialFunction({ getColor()[i] }, { getColor()[i] }, getRandom(1.0, 3.0));
                }
                return result + "]";
            }
        }
    };

    static const pdf::PDFCMSPointer cms = []()
    {
        RasterTestPage empty;
        return RasterTestDrawer::createColorManagement(empty.build(), RasterTestDrawOptions::ColorManagement::LittleCms);
    }();
    double error = 0.0;
    for (int i = 0; i < 12; ++i)
    {
        const int kind = i % 6;
        const Page page([&](RasterTestPage& p)
        {
            p.setGroup("/CS " + (group == 0 ? QByteArray("/DeviceGray") : group == 1 ? QByteArray("/DeviceRGB") : group == 2 ? QByteArray("/DeviceCMYK") :
                                 group == 3 ? p.createIccBased(RasterTestProfiles::createWideRgb(), 3) : p.createIccBased(RasterTestProfiles::createCmyk(false, true), 4)));
            const QByteArray spaceText = space == 0 ? QByteArray("/DeviceGray") : space == 1 ? QByteArray("/DeviceRGB") : space == 2 ? QByteArray("/DeviceCMYK") :
                                         space == 3 ? QByteArray("[/Lab << /WhitePoint [0.9505 1 1.089] /Range [-100 100 -100 100] >>]") : space == 4 ? p.createIccBased(RasterTestProfiles::createRgb(2.2), 3) :
                                         space == 5 ? RasterTestPage::createSeparation("Orange", "/DeviceCMYK", { 0, 0, 0, 0 }, { 0.0, 0.5, 1.0, 0.1 }) :
                                                      p.createDeviceN({ "Orange", "Violet", "Black", "Green" }, { { 0, 0.5, 1, 0 }, { 0.5, 1, 0, 0 }, { 0, 0, 0, 1 }, { 1, 0, 0.8, 0.1 } });
            const bool isRadial = random() % 2 == 0;
            std::vector<double> coordinates;
            for (int j = 0; j < 2; ++j)
            {
                coordinates.insert(coordinates.end(), { getRandom(-50.0, 250.0), getRandom(-50.0, 250.0) });
                if (isRadial)
                {
                    coordinates.push_back(getRandom(0.0, 150.0));
                }
            }
            static const char* const domains[] = { "[0 1]", "[1 0]", "[0.1 0.8]" };
            static const char* const intents[] = { "Perceptual", "RelativeColorimetric", "Saturation", "AbsoluteColorimetric" };
            p.add(QByteArray("/") + intents[random() % 4] + " ri " + p.addShading("/ShadingType " + QByteArray(isRadial ? "3" : "2") + " /ColorSpace " + spaceText + " /Coords [" + RasterTestPage::numbers(coordinates) + "] /Domain " + domains[random() % 3] +
                                                                                 getExtend(random() % 4) + " /Function " + createFunction(p, kind)) + " sh");
        }, QSize(300, 300));
        QVERIFY2(page.errors.empty(), qPrintable(page.errors.empty() ? QString() : page.errors.front().message));

        // The planes of the inks are interpolated too
        pdf::PDFRasterDrawListSettings settings = page.settings;
        settings.cms = cms;
        if (space >= 5 && i >= 6)
        {
            settings.inks = { "Orange", "Violet", "Green" };
        }
        const RasterShadingTestFactory exactFactory(getExactLimits());
        const pdf::PDFRasterDrawList interpolated(*page.scene, settings);
        settings.sourceFactory = &exactFactory;
        const pdf::PDFRasterDrawList exact(*page.scene, settings);
        const double difference = getDifference(page.draw(interpolated), page.draw(exact));
        QVERIFY2(difference <= INTERPOLATION_ERROR, qPrintable(QString("%1, function %2: %3 / 1024").arg(i).arg(kind).arg(1024.0 * difference)));
        error = std::max(error, difference);
    }

    // They are not all exact
    QVERIFY(error > 0.0);
}

void RasterShadingTest::interpolatedJumps_data()
{
    QTest::addColumn<QList<double>>("bounds");
    QTest::addColumn<bool>("isPostScript");
    QTest::addColumn<bool>("isReversed");

    // A quarter is a node of the interpolation. Two bounds are nearer than any point where the error is tested, which is only known from a stitching function.
    for (const bool isReversed : { false, true })
    {
        const char* const suffix = isReversed ? ", reversed" : "";
        QTest::addRow("stitching%s", suffix) << QList<double>{ 0.25, 0.333, 0.7001 } << false << isReversed;
        QTest::addRow("stitching, narrow parts%s", suffix) << QList<double>{ 0.2, 0.2001, 0.51, 0.5102, 0.75, 0.75004, 0.9 } << false << isReversed;
        QTest::addRow("PostScript%s", suffix) << QList<double>{ 0.25, 0.333, 0.7001 } << true << isReversed;
    }
}

void RasterShadingTest::interpolatedJumps()
{
    // A function with constant parts: no pixel has a color between two of them
    QFETCH(QList<double>, bounds);
    QFETCH(bool, isPostScript);
    QFETCH(bool, isReversed);
    // The parts on both sides of a narrow one are the same, so it is not found by them
    const auto getPartColor = [](qsizetype part) { return part % 2 == 0 ? Color{ 0.0, 0.7, 0.5 } : Color{ 1.0, 0.2, 0.5 }; };
    const auto write = [&](const QByteArray& entries)
    {
        return Page::Write([&, entries](RasterTestPage& page)
        {
            QByteArray function;
            if (isPostScript)
            {
                // Each part replaces the color of the previous ones
                function = RasterTestPage::numbers(getPartColor(0)) + " ";
                for (qsizetype i = 0; i < bounds.size(); ++i)
                {
                    function += "3 index " + RasterTestPage::number(bounds[i]) + " ge { pop pop pop " + RasterTestPage::numbers(getPartColor(i + 1)) + " } if ";
                }
                function = page.addStream("/FunctionType 4 /Domain [0 1] /Range [0 1 0 1 0 1]", "{ " + function + "4 3 roll pop }");
            }
            else
            {
                for (qsizetype i = 0; i <= bounds.size(); ++i)
                {
                    function += RasterTestPage::createExponentialFunction(getPartColor(i), getPartColor(i));
                }
                function = "<< /FunctionType 3 /Domain [0 1] /Bounds [" + RasterTestPage::numbers(std::vector<double>(bounds.cbegin(), bounds.cend())) + "] /Encode [" + QByteArray("0 1 ").repeated(bounds.size() + 1) + "] /Functions [" + function + "] >>";
            }
            page.add(page.addShading(entries + " /ColorSpace /DeviceRGB /Extend [true true] /Domain " + (isReversed ? "[1 0]" : "[0 1]") + " /Function " + function) + " sh");
        });
    };
    const auto getExpected = [&](double parameter)
    {
        const double input = std::clamp(isReversed ? 1.0 - parameter : parameter, 0.0, 1.0);
        return getPartColor(std::upper_bound(bounds.cbegin(), bounds.cend(), input) - bounds.cbegin());
    };

    const QPointF start(13.3, 21.7);
    const QPointF axis(151.1, 133.9);
    const QString axial = compare(Image(write("/ShadingType 2 /Coords [" + RasterTestPage::numbers({ start.x(), start.y(), start.x() + axis.x(), start.y() + axis.y() }) + "]")),
                                  [&](double x, double y) -> std::optional<Color> { return getExpected(QPointF::dotProduct(QPointF(x, y) - start, axis) / QPointF::dotProduct(axis, axis)); }, 1.0e-6);
    QVERIFY2(axial.isEmpty(), qPrintable(axial));
    const QString radial = compare(Image(write("/ShadingType 3 /Coords [91.3 87.1 3 91.3 87.1 113.7]")),
                                   [&](double x, double y) -> std::optional<Color> { return getExpected((std::hypot(x - 91.3, y - 87.1) - 3.0) / 110.7); }, 1.0e-6);
    QVERIFY2(radial.isEmpty(), qPrintable(radial));
}

void RasterShadingTest::interpolatedPeaks()
{
    // A PostScript function is not known, but a peak wider than the distance of two nodes (1 / 512 for this axis of 180 pixels) is always found: 1 in it, 0 out of it
    std::mt19937 random(11);
    const QPointF start(11.3, 40.7);
    const QPointF axis(150.0, 99.5);
    for (int i = 0; i < 40; ++i)
    {
        const double begin = 0.01 + 0.95 * double(random() % 100001) / 100000.0;
        const double end = begin + 1.01 / 512.0;
        const Page::Write write = [&](RasterTestPage& page)
        {
            page.add(page.addShading("/ShadingType 2 /ColorSpace /DeviceGray /Extend [true true] /Coords [" + RasterTestPage::numbers({ start.x(), start.y(), start.x() + axis.x(), start.y() + axis.y() }) + "] /Function " +
                                     page.addStream("/FunctionType 4 /Domain [0 1] /Range [0 1]", "{ dup " + QByteArray::number(begin, 'f', 9) + " ge exch " + QByteArray::number(end, 'f', 9) + " lt and { 1 } { 0 } ifelse }")) + " sh");
        };
        const QString failure = compare(Image(write), [&](double x, double y) -> std::optional<Color>
        {
            const double parameter = QPointF::dotProduct(QPointF(x, y) - start, axis) / QPointF::dotProduct(axis, axis);
            return Color(3, parameter >= begin && parameter < end ? 1.0 : 0.0);
        }, 1.0e-6);
        QVERIFY2(failure.isEmpty(), qPrintable(failure));
    }
}

void RasterShadingTest::interpolatedBends_data()
{
    QTest::addColumn<int>("type");
    QTest::newRow("between the tested points") << 0;
    QTest::newRow("samples") << 1;
    QTest::newRow("bounds over a PostScript function") << 2;
    QTest::newRow("between the tested points, only in the first component") << 3;
}

void RasterShadingTest::interpolatedBends()
{
    // Peaks that no node and no tested point shows as they are. The axis has 180 pixels, so there are 32 cells, 512 parts, and 2048 intervals between the tested points.
    QFETCH(int, type);
    const Page::Write write = [type](RasterTestPage& page)
    {
        QByteArray function;
        if (type == 0)
        {
            // Each cell has a jump in its first part, so it is tested in the parts too. The other parts have the peak 2.4 / 2048 in the interval between the first two tested
            // points: the value in the first one is 0.9 / 2048, under the tolerance, and in the second one 0. Only the change of the slope shows it.
            function = page.addStream("/FunctionType 4 /Domain [0 1] /Range [0 1]", "{ dup 32 mul dup floor sub 0.03125 lt { pop 1 } { 512 mul dup floor sub 4 mul 1.385 sub abs 0.0019 mul 0.001171875 exch sub } ifelse }");
        }
        else if (type == 1)
        {
            // Single samples with 1, nearer to each other than the tested points
            QByteArray samples(4096, char(0));
            for (int i = 11; i < samples.size(); i += 37)
            {
                samples[i] = '\xff';
            }
            function = page.addStream("/FunctionType 0 /Domain [0 1] /Range [0 1] /Size [4096] /BitsPerSample 8", samples);
        }
        else if (type == 3)
        {
            // The same peaks as in the first row
            function = page.addStream("/FunctionType 4 /Domain [0 1] /Range [0 1 0 1 0 1]", "{ dup 32 mul dup floor sub 0.03125 lt { pop 1 } { 512 mul dup floor sub 4 mul 1.385 sub abs 0.0019 mul 0.001171875 exch sub } ifelse 0.25 0.5 }");
        }
        else
        {
            // The bends of a PostScript function are not known, but the bounds behind it are
            const QByteArray outer = page.addStream("/FunctionType 4 /Domain [0 1] /Range [0 1]", "{ pop 0 }");
            function = "<< /FunctionType 3 /Domain [0 1] /Bounds [0.2 0.4 0.4002] /Encode [0 1 0 1 0 1 0 1] /Functions [" + outer + " " + outer + RasterTestPage::createExponentialFunction({ 1 }, { 1 }) + " " + outer + "] >>";
        }
        page.add(page.addShading("/ShadingType 2 /ColorSpace " + QByteArray(type == 3 ? "/DeviceRGB" : "/DeviceGray") + " /Extend [true true] /Coords [11.3 40.7 161.3 140.2] /Function " + function) + " sh");
    };
    const Page page(write);
    const Page exactPage(write, QSize(SIZE, SIZE), 128, getExactLimits());
    QVERIFY(page.errors.empty() && exactPage.errors.empty());
    const std::vector<float> exact = exactPage.draw();
    const double difference = getDifference(page.draw(), exact);
    QVERIFY2(difference <= INTERPOLATION_ERROR, qPrintable(QString::number(1024.0 * difference)));

    // Some pixels are in the peaks
    const auto isPeak = [type](float value) { return type == 0 || type == 3 ? value > 0.0011f && value < 0.0012f : value > 0.9f; };
    int count = 0;
    for (size_t i = 0; i < exact.size(); i += 4)
    {
        count += isPeak(exact[i]) ? 1 : 0;
    }
    QVERIFY2(count > 0, qPrintable(QString::number(count)));
}

void RasterShadingTest::interpolatedPixels_data()
{
    QTest::addColumn<QByteArray>("shading");
    QTest::addColumn<QByteArray>("matrix");
    for (const char* const coordinates : { "0 0 200 200", "200 0 0 200", "200 200 0 0", "0 200 200 0", "-40 30 260 150", "260 150 -40 30", "30 260 150 -40", "150 -40 30 260", "-300 -500 900 800" })
    {
        QTest::addRow("axial, %s", coordinates) << QByteArray("/ShadingType 2 /Coords [") + coordinates + "]" << QByteArray();
    }

    // Common center in the page and out of it, both directions, and the axis in the directions of the rows and columns with the same radii or a cone
    for (const char* const coordinates : { "100 100 0 100 100 150", "100 100 150 100 100 0", "-60 -30 20 -60 -30 400", "290 100 350 290 100 20", "100 280 10 100 280 320", "-200 100 120 420 100 120", "100 -200 120 100 420 120", "100 -150 0 100 -50 100", "-150 100 200 40 100 10" })
    {
        QTest::addRow("radial, %s", coordinates) << QByteArray("/ShadingType 3 /Coords [") + coordinates + "]" << QByteArray();
    }
    QTest::newRow("axial, narrow space") << QByteArray("/ShadingType 2 /Coords [0 0 2000 200]") << QByteArray("0.1 0 0 1 0 0 cm ");
    QTest::newRow("radial, narrow space") << QByteArray("/ShadingType 3 /Coords [1000 100 0 1000 100 1000]") << QByteArray("0.1 0 0 1 0 0 cm ");
    QTest::newRow("radial, turned space") << QByteArray("/ShadingType 3 /Coords [100 -100 0 100 -100 150]") << QByteArray("0 1 -1 0 0 0 cm ");
}

void RasterShadingTest::interpolatedPixels()
{
    // The colors of a smooth and long shading are interpolated in all parts of the page, wherever the shading is: exact ones would take several times longer. An interpolated color has only rarely
    // the bits of the exact one.
    QFETCH(QByteArray, shading);
    QFETCH(QByteArray, matrix);
    const Page::Write write = [&](RasterTestPage& page)
    {
        page.add(matrix + page.addShading(shading + " /ColorSpace /DeviceRGB /Function " + RasterTestPage::createExponentialFunction({ 0.03, 0.9, 0.11 }, { 0.97, 0.07, 0.83 }, 1.7)) + " sh");
    };
    const Page page(write);
    const Page exactPage(write, QSize(SIZE, SIZE), 128, getExactLimits());
    QVERIFY(page.errors.empty() && exactPage.errors.empty());
    const std::vector<float> values = page.draw();
    const std::vector<float> exact = exactPage.draw();
    QVERIFY(getDifference(values, exact) <= INTERPOLATION_ERROR);

    constexpr int BLOCK_SIZE = 20;
    int blockCount = 0;
    for (int top = 0; top < SIZE; top += BLOCK_SIZE)
    {
        for (int left = 0; left < SIZE; left += BLOCK_SIZE)
        {
            int paintedCount = 0;
            int sameCount = 0;
            for (int i = 0; i < BLOCK_SIZE * BLOCK_SIZE; ++i)
            {
                const size_t pixel = 4 * (size_t(top + i / BLOCK_SIZE) * SIZE + size_t(left + i % BLOCK_SIZE));
                paintedCount += exact[pixel + 3] == 1.0f ? 1 : 0;
                sameCount += exact[pixel + 3] == 1.0f && std::equal(&exact[pixel], &exact[pixel] + 3, &values[pixel]) ? 1 : 0;
            }
            if (paintedCount > BLOCK_SIZE * BLOCK_SIZE / 2)
            {
                ++blockCount;
                QVERIFY2(3 * sameCount < 2 * paintedCount, qPrintable(QString("(%1, %2): %3 of %4").arg(left).arg(top).arg(sameCount).arg(paintedCount)));
            }
        }
    }
    QVERIFY2(blockCount > 10, qPrintable(QString::number(blockCount)));
}

void RasterShadingTest::exactColors_data()
{
    QTest::addColumn<QByteArray>("entries");
    QTest::addColumn<QByteArray>("program");
    QTest::addColumn<bool>("isAllExact");
    const QByteArray axial = "/ShadingType 2 /Coords [13 17 171 93] ";
    QTest::newRow("smooth") << axial << QByteArray("{ dup mul }") << false;

    // Nearly every value is another one, so no interval can be interpolated
    QTest::newRow("noise") << axial << QByteArray("{ 1234567 mul sin 2 div 0.5 add }") << true;
    QTest::newRow("steep start") << axial << QByteArray("{ dup 0.05 lt { sqrt } if }") << false;

    // An error of the function: the stack is empty
    QTest::newRow("error") << axial << QByteArray("{ dup 0.52 gt { dup 0.97 lt { pop pop } if } if }") << false;

    // Shadings that have too few colors
    QTest::newRow("parallel to the rows") << QByteArray("/ShadingType 2 /Coords [13 17 171 17] ") << QByteArray("{ dup mul }") << true;
    QTest::newRow("parallel to the columns") << QByteArray("/ShadingType 2 /Coords [13 17 13 170] ") << QByteArray("{ dup mul }") << true;
    QTest::newRow("short") << QByteArray("/ShadingType 2 /Extend [true true] /Coords [50 60 60 70] ") << QByteArray("{ dup mul }") << true;
    QTest::newRow("empty domain") << QByteArray("/ShadingType 2 /Coords [13 17 171 93] /Domain [0.3 0.3] ") << QByteArray("{ dup mul }") << true;
}

void RasterShadingTest::exactColors()
{
    // Where the interpolation is not precise enough, the bits are those of the exact computation
    QFETCH(QByteArray, entries);
    QFETCH(QByteArray, program);
    QFETCH(bool, isAllExact);
    const Page::Write write = [&](RasterTestPage& page) { page.add(page.addShading(entries + "/ColorSpace /DeviceGray /Function " + page.addStream("/FunctionType 4 /Domain [0 1] /Range [0 1]", program)) + " sh"); };
    const Page page(write);
    const Page exactPage(write, QSize(SIZE, SIZE), 128, getExactLimits());
    QVERIFY(page.errors.empty() && exactPage.errors.empty());
    const double difference = getDifference(page.draw(), exactPage.draw());
    QVERIFY2(difference <= INTERPOLATION_ERROR, qPrintable(QString::number(1024.0 * difference)));
    QCOMPARE(difference == 0.0, isAllExact);
}

void RasterShadingTest::memoryOfInterpolation()
{
    // The colors of a page without the memory for them are exact, without an error. The memory of a shading does not grow with its length.
    for (const double length : { 200.0, 1.0e7 })
    {
        const Page::Write write = [length](RasterTestPage& page) { page.add(page.addShading("/ShadingType 2 /ColorSpace /DeviceRGB /Extend [true true] /Coords [" + RasterTestPage::numbers({ -0.7 * length, -0.3 * length, 0.7 * length, 0.4 * length }) + "]" + getGradientFunction()) + " sh"); };
        const Page page(write);
        const std::vector<float> exact = Page(write, QSize(SIZE, SIZE), 128, getExactLimits()).draw();
        const auto isExact = [&](qint64 memory)
        {
            pdf::PDFRasterDrawListSettings settings = page.settings;
            settings.maximumPreparationMemory = memory;
            const pdf::PDFRasterDrawList list(*page.scene, settings);
            const std::vector<float> values = page.draw(list);
            return list.isValid() && list.getErrors().empty() && list.getElementCount() == 1 && getDifference(values, exact) <= INTERPOLATION_ERROR ? std::optional(values == exact) : std::nullopt;
        };
        QCOMPARE(isExact(8 * 100), std::optional(true));
        QCOMPARE(isExact(8 * 80 * 1024), std::optional(false));
        QCOMPARE(isExact(page.settings.maximumPreparationMemory), std::optional(false));
    }
}

void RasterShadingTest::budgetOfInterpolation()
{
    // The tables of 100 shadings in a soft mask have at least 256 * 17 * 4 bytes, nearly 2 MB, but they leave seven eighths of the memory of the page for the mesh
    const Page page([](RasterTestPage& p)
    {
        QByteArray content;
        for (int i = 0; i < 100; ++i)
        {
            content += p.addShading("/ShadingType 2 /ColorSpace /DeviceGray /Extend [true true] /Coords [0 0 200 " + RasterTestPage::number(150.0 + 0.3 * i) + "] /Function " + RasterTestPage::createExponentialFunction({ 0.2 }, { 1.0 }, 2.0)) + " sh ";
        }
        std::mt19937 random(3);
        RasterTestMeshData mesh;
        for (int i = 0; i < 5000; ++i)
        {
            const QPointF position(random() % 150, random() % 150);
            for (const QPointF& point : { QPointF(0, 0), QPointF(10, 0), QPointF(0, 10) })
            {
                mesh.addFlag(0).addPoint(position + point).addColor({ 0.5 });
            }
        }
        const QByteArray masked = p.addMaskState(p.createSoftMask("Luminosity", p.addGroup(content, true, false, "/DeviceGray")));
        p.add("q " + masked + " gs 1 0 0 rg 0 0 100 100 re f Q " + p.addMeshShading("/ShadingType 4 /ColorSpace /DeviceGray", mesh, 1) + " sh");
    }, QSize(1500, 1500));
    QVERIFY(page.errors.empty());
    const auto getElementCount = [&page](qint64 memory)
    {
        pdf::PDFRasterDrawListSettings settings = page.settings;
        settings.maximumPreparationMemory = memory;
        return pdf::PDFRasterDrawList(*page.scene, settings).getElementCount();
    };

    // The mesh has 15000 vertices with 32 bytes and 5000 triangles with 40 bytes
    constexpr qint64 MESH_SIZE = 15000 * 32 + 5000 * 40;
    QCOMPARE(getElementCount(2 * MESH_SIZE), 2);
    QCOMPARE(getElementCount(MESH_SIZE / 2), 1);
}

void RasterShadingTest::objectsOfInterpolation()
{
    // An object smaller than the colors for its interpolation has exact ones, more objects painted by one source share them
    const auto isExact = [](const Page::Write& paint)
    {
        const Page::Write write = [&paint](RasterTestPage& p)
        {
            p.add("/Pattern cs " + p.addShadingPattern("/ShadingType 2 /ColorSpace /DeviceRGB /Extend [true true] /Coords [0 0 190 170]" + getGradientFunction()) + " scn ");
            paint(p);
        };
        const std::vector<float> values = Page(write).draw();
        const std::vector<float> exact = Page(write, QSize(SIZE, SIZE), 128, getExactLimits()).draw();
        const bool isPainted = std::any_of(exact.cbegin(), exact.cend(), [](float value) { return value > 0.0f; });
        return isPainted && getDifference(values, exact) <= INTERPOLATION_ERROR ? std::optional(values == exact) : std::nullopt;
    };
    QCOMPARE(isExact([](RasterTestPage& p) { p.add("90 90 3 3 re f"); }), std::optional(true));
    QCOMPARE(isExact([](RasterTestPage& p) { p.add("50 50 80 80 re f"); }), std::optional(false));
    QCOMPARE(isExact([](RasterTestPage& p)
    {
        for (int i = 0; i < 400; ++i)
        {
            p.add(RasterTestPage::rect(QRectF(10.0 * (i % 20), 10.0 * (i / 20), 3.0, 3.0)) + "f ");
        }
    }), std::optional(false));

    // The pattern paints one stencil mask, or strips thinner than a pixel, which are joined to one object
    const auto paintStencils = [](RasterTestPage& p, int count)
    {
        const QByteArray stencil = p.addResource("XObject", p.addStream("/Subtype /Image /ImageMask true /Width 8 /Height 4 /BitsPerComponent 1 /Decode [0 1]", QByteArray(4, char(0x3C))));
        for (int i = 0; i < count; ++i)
        {
            p.add("q " + RasterTestPage::numbers({ 160.0, 0.0, 0.0, 160.0 / count, 20.0, 20.0 + 160.0 / count * i }) + " cm " + stencil + " Do Q ");
        }
    };
    QCOMPARE(isExact([&](RasterTestPage& p) { paintStencils(p, 1); }), std::optional(false));
    QCOMPARE(isExact([&](RasterTestPage& p) { paintStencils(p, 320); }), std::optional(false));
}

void RasterShadingTest::colorSpaces_data()
{
    // Color space, the number of its components, the values of a color
    QTest::addColumn<int>("space");
    QTest::addColumn<QList<double>>("color");
    QTest::newRow("DeviceGray") << 0 << QList<double>{ 0.3 };
    QTest::newRow("DeviceRGB") << 1 << QList<double>{ 0.3, 0.6, 0.9 };
    QTest::newRow("DeviceCMYK") << 2 << QList<double>{ 0.3, 0.6, 0.9, 0.2 };
    QTest::newRow("Lab") << 3 << QList<double>{ 60.0, 30.0, -40.0 };
    QTest::newRow("ICC") << 4 << QList<double>{ 0.3, 0.6, 0.9 };
    QTest::newRow("Separation") << 5 << QList<double>{ 0.7 };
    QTest::newRow("DeviceN") << 6 << QList<double>{ 0.7, 0.2, 0.4 };
    QTest::newRow("Indexed") << 7 << QList<double>{ 1.0 };
    QTest::newRow("CalRGB") << 8 << QList<double>{ 0.3, 0.6, 0.9 };
    QTest::newRow("DeviceN with 32 colorants") << 9 << []() { QList<double> color; for (int i = 0; i < 32; ++i) { color << i / 64.0; } return color; }();
}

void RasterShadingTest::colorSpaces()
{
    // A shading of one color is the same as a fill of this color, whatever the type of the shading is
    QFETCH(int, space);
    QFETCH(QList<double>, color);
    const std::vector<double> values(color.cbegin(), color.cend());
    const auto createSpace = [space](RasterTestPage& page) -> QByteArray
    {
        switch (space)
        {
            case 0:
                return "/DeviceGray";
            case 1:
                return "/DeviceRGB";
            case 2:
                return "/DeviceCMYK";
            case 3:
                return "[/Lab << /WhitePoint [0.9505 1 1.089] /Range [-100 100 -100 100] >>]";
            case 4:
                return page.createIccBased(RasterTestProfiles::createRgb(2.2), 3);
            case 5:
                return RasterTestPage::createSeparation("Orange", "/DeviceCMYK", { 0, 0, 0, 0 }, { 0.0, 0.5, 1.0, 0.1 });
            case 6:
                return page.createDeviceN({ "Orange", "Violet", "Black" }, { { 0, 0.5, 1, 0 }, { 0.5, 1, 0, 0 }, { 0, 0, 0, 1 } });
            case 7:
                return RasterTestPage::createIndexed("/DeviceRGB", { 255, 0, 0, 51, 102, 204 }, 3);
            case 8:
                return "[/CalRGB << /WhitePoint [0.9505 1 1.089] /Gamma [2.2 2.2 2.2] /Matrix [0.4124 0.2126 0.0193 0.3576 0.7152 0.1192 0.1805 0.0722 0.9505] >>]";
            default:
            {
                QByteArrayList names;
                std::vector<std::vector<double>> inks;
                for (int i = 0; i < 32; ++i)
                {
                    names << "Ink" + QByteArray::number(i);
                    inks.push_back({ i % 4 == 0 ? 0.1 : 0.0, i % 4 == 1 ? 0.1 : 0.0, i % 4 == 2 ? 0.1 : 0.0, 0.0 });
                }
                return page.createDeviceN(names, inks);
            }
        }
    };

    const Image image([&](RasterTestPage& page)
    {
        const QByteArray spaceText = createSpace(page);
        page.add("q 0 0 100 100 re W n " + page.addShading("/ShadingType 2 /ColorSpace " + spaceText + " /Coords [0 0 200 0] /Function " + RasterTestPage::createExponentialFunction(values, values)) + " sh Q ");
        page.add(page.addColorSpace(spaceText) + " cs " + RasterTestPage::numbers(values) + " scn 100 0 100 100 re f ");

        // A mesh with /Decode, whose both ends are the color
        std::vector<double> decode = { 0.0, 255.0, 0.0, 255.0 };
        Bits bits;
        for (const auto& [x, y] : { std::pair(0, 100), std::pair(100, 100), std::pair(0, 200), std::pair(100, 200) })
        {
            bits.add(quint64(x), 8).add(quint64(y), 8);
            for (size_t i = 0; i < values.size(); ++i)
            {
                bits.add(i % 2, 1);
            }
            bits.align();
        }
        for (const double value : values)
        {
            decode.insert(decode.end(), { value, value });
        }
        page.add(page.addResource("Shading", page.addStream("/ShadingType 5 /VerticesPerRow 2 /BitsPerCoordinate 8 /BitsPerComponent 1 /ColorSpace " + spaceText + " /Decode [" + RasterTestPage::numbers(decode) + "]", bits.getData())) + " sh");
    });
    QVERIFY2(image.errors.isEmpty(), qPrintable(image.errors.join("; ")));
    bool isColored = false;
    for (int channel = 0; channel < 4; ++channel)
    {
        const double expected = image.getValue(150, 50, channel);
        isColored = isColored || (channel < 3 && expected > 0.05 && expected < 0.95);
        QVERIFY2(std::abs(image.getValue(50, 50, channel) - expected) < 2.0e-6, qPrintable(QString("Function, channel %1: %2, expected %3").arg(channel).arg(image.getValue(50, 50, channel)).arg(expected)));
        QVERIFY2(std::abs(image.getValue(50, 150, channel) - expected) < 2.0e-6, qPrintable(QString("Mesh, channel %1: %2, expected %3").arg(channel).arg(image.getValue(50, 150, channel)).arg(expected)));
    }
    QVERIFY(isColored);
}

void RasterShadingTest::limitedColors_data()
{
    QTest::addColumn<bool>("isBackground");
    QTest::newRow("function") << false;
    QTest::newRow("background") << true;
}

void RasterShadingTest::limitedColors()
{
    // A component out of the range of the color space is the nearest one in it, before the conversion (8.6.5.4)
    QFETCH(bool, isBackground);
    const auto getColor = [&](const std::vector<double>& color)
    {
        const Image image([&](RasterTestPage& page)
        {
            const QByteArray text = "/ShadingType 2 /ColorSpace [/Lab << /WhitePoint [0.9505 1 1.089] /Range [-20 20 -10 30] >>] ";
            if (isBackground)
            {
                page.add("/Pattern cs " + page.addShadingPattern(text + "/Coords [300 0 400 0] /Background [" + RasterTestPage::numbers(color) + "] /Function " + RasterTestPage::createExponentialFunction({ 0, 0, 0 }, { 0, 0, 0 })) + " scn 0 0 200 200 re f");
            }
            else
            {
                page.add(page.addShading(text + "/Coords [0 0 200 0] /Function " + RasterTestPage::createExponentialFunction(color, color)) + " sh");
            }
        });
        return image.errors.isEmpty() && image.getAlpha(100, 100) == 1.0 ? Color{ image.getValue(100, 100, 0), image.getValue(100, 100, 1), image.getValue(100, 100, 2) } : Color();
    };
    const Color limited = getColor({ 50, 20, -10 });
    QCOMPARE(limited.size(), size_t(3));
    QCOMPARE(getColor({ 50, 60, -80 }), limited);
    QVERIFY(getColor({ 50, 10, 0 }) != limited);
    QCOMPARE(getColor({ 120, -50, 80 }), getColor({ 100, -20, 30 }));
}

void RasterShadingTest::renderingIntent()
{
    // The intent of a shading pattern is that of the beginning of its content, or of its /ExtGState (11.6.7), not that of the painted object. The initial intent
    // is RelativeColorimetric (8.6.5.8). The source gets it in PDFRasterShading.
    const Page page([](RasterTestPage& p)
    {
        const QByteArray shading = "/ShadingType 2 /ColorSpace /DeviceRGB /Coords [0 0 200 0]" + getGradientFunction();
        p.add("/Saturation ri /Pattern cs " + p.addShadingPattern(shading) + " scn 0 0 100 100 re f " + p.addShadingPattern(shading, "/ExtGState << /RI /AbsoluteColorimetric >>") + " scn 100 0 100 100 re f " + p.addShading(shading) + " sh");
    });
    QVERIFY(page.errors.empty());
    QCOMPARE(page.scene->shadings.size(), size_t(3));
    QCOMPARE(page.scene->shadings[0].renderingIntent, pdf::RenderingIntent::RelativeColorimetric);
    QCOMPARE(page.scene->shadings[1].renderingIntent, pdf::RenderingIntent::AbsoluteColorimetric);
    QCOMPARE(page.scene->shadings[2].renderingIntent, pdf::RenderingIntent::Saturation);
}

void RasterShadingTest::boundingBox()
{
    // /BBox clips the shading in its own space with the exact area, also of a turned one, together with the ends of the shading
    const QTransform matrix(0.8, 0.6, -0.6, 0.8, 60, 10);
    const QTransform inverse = matrix.inverted();
    const QRectF box(20.25, 15.5, 90, 60.25);
    const auto isInside = [&](double x, double y) { const QPointF point = inverse.map(QPointF(x, y)); return point.x() >= box.left() && point.x() <= box.right() && point.y() >= box.top() && point.y() <= box.bottom(); };
    const QByteArray boxText = " /BBox [" + RasterTestPage::numbers({ box.left(), box.top(), box.right(), box.bottom() }) + "]";
    for (const bool isExtended : { true, false })
    {
        const Image image([&](RasterTestPage& page) { page.add(RasterTestPage::concat(matrix) + page.addShading("/ShadingType 2 /ColorSpace /DeviceRGB /Coords [40 0 80 0]" + getExtend(isExtended ? 3 : 0) + boxText + getGradientFunction()) + " sh"); }, getExactLimits());
        const QString failure = compare(image, [&](double x, double y) -> std::optional<Color>
        {
            const double t = (inverse.map(QPointF(x, y)).x() - 40.0) / 40.0;
            return isInside(x, y) && (isExtended || (t >= 0.0 && t <= 1.0)) ? std::optional(getGradient(std::clamp(t, 0.0, 1.0))) : std::nullopt;
        }, 1.0e-5);
        QVERIFY2(failure.isEmpty(), qPrintable(failure));
    }

    // A mesh too, and the box parallel to the axes has exactly its area
    RasterTestMeshData mesh;
    addPatch(mesh, getStraightPoints({ QPointF(10, 10), QPointF(10, 190), QPointF(190, 190), QPointF(190, 10) }), getCornerColors());
    const Image image(writeMesh("/ShadingType 6 /ColorSpace /DeviceRGB /BBox [30.25 40 100 150.125]", mesh, 3));
    QVERIFY(image.errors.isEmpty());
    for (const auto& [x, y, area] : { std::tuple(30, 100, 0.75), std::tuple(50, 150, 0.125), std::tuple(30, 150, 0.75 * 0.125) })
    {
        QVERIFY2(std::abs(image.getAlpha(x, y) - area) < 1.0e-5, qPrintable(QString("(%1, %2): %3, expected %4").arg(x).arg(y).arg(image.getAlpha(x, y)).arg(area)));
    }
    QVERIFY(image.getAlpha(29, 100) == 0.0 && image.getAlpha(100, 100) == 0.0 && image.getAlpha(99, 100) == 1.0 && image.getAlpha(50, 39) == 0.0);

    // A box without an area paints nothing, and one over the whole page clips nothing: the source has no shape
    const Image empty([](RasterTestPage& page) { page.add(page.addShading("/ShadingType 2 /ColorSpace /DeviceRGB /Coords [0 0 200 0] /BBox [50 50 50 100]" + getGradientFunction()) + " sh"); });
    QVERIFY(empty.errors.isEmpty() && !empty.isPainted());
    for (const auto& [pageBox, extend, hasShape] : { std::tuple("[0 0 200 200]", 3, false), std::tuple("[0 0 200 199.9]", 3, true), std::tuple("[0 0 199.9 200]", 3, true), std::tuple("[0.1 0 200 200]", 3, true), std::tuple("[0 0.1 200 200]", 3, true),
                                                 std::tuple("[0 0 200 200]", 1, true), std::tuple("[0 0 200 200]", 2, true) })
    {
        const Page page([&](RasterTestPage& p) { p.add(p.addShading("/ShadingType 2 /ColorSpace /DeviceRGB /Coords [50 0 150 0] /BBox " + QByteArray(pageBox) + getExtend(extend) + getGradientFunction()) + " sh"); });
        QCOMPARE(page.drawList->getSource(0).hasShape(), hasShape);
    }
}

void RasterShadingTest::sidesOfBoundingBox_data()
{
    // The space of the shading is moved, so that the other coordinate of the whole page would be inside of the side
    QTest::addColumn<QByteArray>("matrix");
    QTest::addColumn<QByteArray>("box");
    QTest::addColumn<QPoint>("inside");
    QTest::addColumn<QPoint>("outside");
    QTest::newRow("left") << QByteArray("1 0 0 1 0 -300") << QByteArray("50 -1000 1000 1000") << QPoint(60, 100) << QPoint(40, 100);
    QTest::newRow("right") << QByteArray("1 0 0 1 0 300") << QByteArray("-1000 -1000 150 1000") << QPoint(140, 100) << QPoint(160, 100);
    QTest::newRow("bottom") << QByteArray("1 0 0 1 -300 0") << QByteArray("-1000 50 1000 1000") << QPoint(100, 60) << QPoint(100, 40);
    QTest::newRow("top") << QByteArray("1 0 0 1 300 0") << QByteArray("-1000 -1000 1000 150") << QPoint(100, 140) << QPoint(100, 160);
}

void RasterShadingTest::sidesOfBoundingBox()
{
    QFETCH(QByteArray, matrix);
    QFETCH(QByteArray, box);
    QFETCH(QPoint, inside);
    QFETCH(QPoint, outside);
    const Image image([&](RasterTestPage& page) { page.add(matrix + " cm " + page.addShading("/ShadingType 2 /ColorSpace /DeviceRGB /Coords [0 0 200 0] /Extend [true true] /BBox [" + box + "]" + getGradientFunction()) + " sh"); });
    QVERIFY(image.errors.isEmpty());
    QCOMPARE(image.getAlpha(inside.x(), inside.y()), 1.0);
    QCOMPARE(image.getAlpha(outside.x(), outside.y()), 0.0);
}

void RasterShadingTest::boundingBoxAtCorners_data()
{
    QTest::addColumn<QSize>("size");
    QTest::addColumn<int>("corner");
    QTest::addColumn<double>("part");
    for (const QSize& size : { QSize(200, 100), QSize(100, 200) })
    {
        for (int corner = 0; corner < 4; ++corner)
        {
            for (const double part : { 10.0, 0.45 })
            {
                QTest::addRow("%d x %d, corner %d, %.2f pixels", size.width(), size.height(), corner, part) << size << corner << part;
            }
        }
    }
}

void RasterShadingTest::boundingBoxAtCorners()
{
    // A side of a turned box cuts one corner of the page, everything else of the page is in the box
    QFETCH(QSize, size);
    QFETCH(int, corner);
    QFETCH(double, part);

    // In pixels: the direction out of the page has 30 degrees to one of its sides, and the side of the box is the part before the corner in this direction
    const double angle = (corner * 90.0 + 30.0) * std::acos(-1.0) / 180.0;
    const QPointF outside(std::cos(angle), std::sin(angle));
    const QPointF point(outside.x() > 0.0 ? size.width() : 0.0, outside.y() > 0.0 ? size.height() : 0.0);
    const QTransform toPixels(outside.y(), -outside.x(), outside.x(), outside.y(), point.x(), point.y());

    // The page has 200 x 200 units, y goes up
    const QTransform toPage = toPixels * QTransform(200.0 / size.width(), 0.0, 0.0, -200.0 / size.height(), 0.0, 200.0);
    const Page page([&](RasterTestPage& p)
    {
        p.add(RasterTestPage::concat(toPage) + p.addShading("/ShadingType 2 /ColorSpace /DeviceRGB /Coords [0 0 1 0] /Extend [true true] /BBox [-1000 -1000 1000 " + RasterTestPage::number(-part) + "]" + getGradientFunction()) + " sh");
    }, size);
    QVERIFY(page.errors.empty());
    const std::vector<float> values = page.draw();
    double cutArea = 0.0;
    for (int y = 0; y < size.height(); ++y)
    {
        for (int x = 0; x < size.width(); ++x)
        {
            constexpr int COUNT = 32;
            const auto getDistance = [&](double pixelX, double pixelY) { return QPointF::dotProduct(QPointF(pixelX, pixelY) - point, outside) + part; };
            const double distance = getDistance(x + 0.5, y + 0.5);
            double expected = distance > 0.0 ? 0.0 : 1.0;
            if (std::abs(distance) < 1.0)
            {
                int count = 0;
                for (int i = 0; i < COUNT * COUNT; ++i)
                {
                    count += getDistance(x + (i % COUNT + 0.5) / COUNT, y + (i / COUNT + 0.5) / COUNT) <= 0.0 ? 1 : 0;
                }
                expected = double(count) / (COUNT * COUNT);
            }
            cutArea += 1.0 - expected;
            const double alpha = double(values[(size_t(y) * size_t(size.width()) + size_t(x)) * 4 + 3]);
            QVERIFY2(std::abs(alpha - expected) < 0.04, qPrintable(QString("(%1, %2): %3, expected %4").arg(x).arg(y).arg(alpha).arg(expected)));
        }
    }

    // A triangle with the height of the part and the angles of 30 and 60 degrees
    QVERIFY(std::abs(cutArea - part * part * 0.5 * (std::sqrt(3.0) + 1.0 / std::sqrt(3.0))) < 0.05 * part);
}

void RasterShadingTest::background_data()
{
    QTest::addColumn<int>("type");
    QTest::newRow("function-based") << 1;
    QTest::newRow("axial") << 2;
    QTest::newRow("radial") << 3;
    QTest::newRow("mesh") << 5;
    QTest::newRow("nothing but the background") << 0;
    QTest::newRow("mesh out of the page") << 4;
}

void RasterShadingTest::background()
{
    // /Background is under the whole painted object, also out of /BBox; sh does not use it (Table 77). On the edge the shading of one color c with the shape s
    // knocks it out: s c + (1 - s) b, and the shape is 1 (11.6.7).
    QFETCH(int, type);
    const Color background = { 0.2, 0.6, 0.4 };
    const Color color = { 1.0, 0.0, 0.8 };
    const auto addShading = [&](RasterTestPage& page) -> QByteArray
    {
        const QByteArray common = " /ColorSpace /DeviceRGB /Background [0.2 0.6 0.4] ";
        const QByteArray function = " /Function " + RasterTestPage::createExponentialFunction(color, color);
        switch (type)
        {
            case 1:
                return page.addShading("/ShadingType 1 /Domain [40.25 100 0 200] /BBox [0 50 200 150.5]" + common + "/Function " + page.addStream("/FunctionType 4 /Domain [0 200 0 200] /Range [0 1 0 1 0 1]", "{ pop pop 1 0 0.8 }"));
            case 2:
                return page.addShading("/ShadingType 2 /Coords [40.25 0 100 0] /BBox [0 50 200 150.5]" + common + function);
            case 3:
                return page.addShading("/ShadingType 3 /Coords [70 100 0 70 100 1000] /BBox [40.25 50 100 150.5]" + common + function);
            case 0:
                return page.addShading("/ShadingType 2 /Coords [50 50 50 50]" + common + function);
            default:
            {
                RasterTestMeshData mesh(type == 5 ? 0.0 : 512.0);
                for (const QPointF& point : { QPointF(40.25, 50), QPointF(100, 50), QPointF(40.25, 150.5), QPointF(100, 150.5) })
                {
                    mesh.addPoint(point + QPointF(type == 5 ? 0.0 : 512.0, type == 5 ? 0.0 : 512.0)).addColor(color);
                }
                return page.addMeshShading("/ShadingType 5 /VerticesPerRow 2" + common, mesh, 3, false);
            }
        }
    };
    const bool isShading = type != 0 && type != 4;

    const Image pattern([&](RasterTestPage& page) { page.add("/Pattern cs " + page.addPatternOfShading(addShading(page)) + " scn 20 20 160 160 re f"); });
    QVERIFY2(pattern.errors.isEmpty(), qPrintable(pattern.errors.join("; ")));
    const Image direct([&](RasterTestPage& page) { page.add("20 20 160 160 re W n " + addShading(page) + " sh"); });
    QVERIFY2(direct.errors.isEmpty(), qPrintable(direct.errors.join("; ")));
    for (const auto& [x, y, shape] : { std::tuple(30, 100, 0.0), std::tuple(40, 100, 0.75), std::tuple(41, 100, 1.0), std::tuple(99, 50, 1.0), std::tuple(100, 100, 0.0), std::tuple(70, 49, 0.0), std::tuple(70, 150, 0.5), std::tuple(70, 151, 0.0),
                                       std::tuple(179, 179, 0.0) })
    {
        const double expectedShape = isShading ? shape : 0.0;
        QVERIFY(std::abs(direct.getAlpha(x, y) - expectedShape) <= 1.0 / 64.0);
        QCOMPARE(pattern.getAlpha(x, y), 1.0);
        for (int i = 0; i < 3; ++i)
        {
            const double expected = expectedShape * color[size_t(i)] + (1.0 - expectedShape) * background[size_t(i)];
            QVERIFY2(std::abs(pattern.getValue(x, y, i) - expected) < 1.0 / 64.0 + 1.0e-5, qPrintable(QString("(%1, %2): %3, expected %4").arg(x).arg(y).arg(pattern.getValue(x, y, i)).arg(expected)));
            QVERIFY(expectedShape < 0.5 || std::abs(direct.getValue(x, y, i) - color[size_t(i)]) < 1.0e-5);
        }
    }
    QCOMPARE(pattern.getAlpha(10, 100), 0.0);
}

void RasterShadingTest::sharedEdge()
{
    // /BBox and the end of the shading at the same place in the middle of a pixel: the area is counted once
    const Image image([](RasterTestPage& page) { page.add(page.addShading("/ShadingType 2 /ColorSpace /DeviceRGB /Coords [40.5 0 100.5 0] /BBox [40.5 0 100.5 200]" + getGradientFunction()) + " sh"); });
    QVERIFY(image.errors.isEmpty());
    QVERIFY(std::abs(image.getAlpha(40, 100) - 0.5) < 1.0e-6 && std::abs(image.getAlpha(100, 100) - 0.5) < 1.0e-6);
}

// ---------------------------------------------------------------------------------------------------------------------
//  Meshes
// ---------------------------------------------------------------------------------------------------------------------

void RasterShadingTest::fillAndStroke()
{
    // One object with other shadings of its fill and of its stroke; the width of the line is 20
    const Image image([](RasterTestPage& page)
    {
        const auto getShading = [](const std::vector<double>& color) { return "/ShadingType 2 /ColorSpace /DeviceRGB /Coords [0 0 200 0] /Function " + RasterTestPage::createExponentialFunction(color, color); };
        page.add("20 w /Pattern cs " + page.addShadingPattern(getShading({ 1, 0, 0 })) + " scn /Pattern CS " + page.addShadingPattern(getShading({ 0, 0, 1 })) + " SCN 50 50 100 100 re B");
    });
    QVERIFY(image.errors.isEmpty());
    QVERIFY(image.getValue(100, 100, 0) == 1.0 && image.getValue(100, 100, 2) == 0.0);
    QVERIFY(image.getValue(50, 100, 0) == 0.0 && image.getValue(50, 100, 2) == 1.0);
}

void RasterShadingTest::triangles_data()
{
    // Small ones, large ones, with a horizontal and a vertical side, both orientations
    QTest::addColumn<QPolygonF>("triangle");
    const std::vector<std::pair<const char*, QPolygonF>> triangles = {
        { "large", QPolygonF({ QPointF(20.25, 15.5), QPointF(180, 60), QPointF(70, 185) }) }, { "right angle", QPolygonF({ QPointF(20.25, 20.75), QPointF(150.5, 20.75), QPointF(20.25, 160) }) },
        { "small", QPolygonF({ QPointF(50.25, 50.5), QPointF(55.75, 51), QPointF(52, 57.25) }) }, { "in one pixel", QPolygonF({ QPointF(50, 50), QPointF(50.875, 50.125), QPointF(50.25, 50.875) }) },
        { "thin", QPolygonF({ QPointF(20, 20), QPointF(180, 150), QPointF(180, 152) }) }, { "over the page", QPolygonF({ QPointF(-30, -40), QPointF(250, 10), QPointF(60, 253) }) } };
    for (const auto& [name, triangle] : triangles)
    {
        QTest::addRow("%s", name) << triangle;
        QTest::addRow("%s, other orientation", name) << QPolygonF({ triangle[0], triangle[2], triangle[1] });
    }
}

void RasterShadingTest::triangles()
{
    // Gouraud interpolation (8.7.4.5.5): the color is the mean of the colors of the vertices by the areas
    QFETCH(QPolygonF, triangle);
    const std::array<QPointF, 3> points = { triangle[0], triangle[1], triangle[2] };
    const std::vector<Color> colors = { { 1.0, 0.0, 0.25 }, { 0.0, 1.0, 0.5 }, { 0.5, 0.25, 1.0 } };
    RasterTestMeshData mesh(-256.0, 1.0 / 64.0);
    for (size_t i = 0; i < 3; ++i)
    {
        // Only the flag of the first vertex is used, those of the next two are ignored
        mesh.addFlag(i == 0 ? 0 : 2).addPoint(points[i]).addColor(colors[i]);
    }
    const Image image(writeMesh("/ShadingType 4 /ColorSpace /DeviceRGB", mesh, 3));
    const double size = std::sqrt(std::abs(cross(points[0], points[1], points[2])));
    const QString failure = compare(image, [&](double x, double y) -> std::optional<Color>
    {
        const std::optional<std::array<double, 3>> weights = getWeights(points, QPointF(x, y));
        return weights ? std::optional(mix(colors, { weights->cbegin(), weights->cend() })) : std::nullopt;
    }, 5.0e-5);
    QVERIFY2(failure.isEmpty(), qPrintable(failure));

    // The color of a pixel on the edge is that of some point of its painted part
    int edgeCount = 0;
    for (int y = 0; y < SIZE; ++y)
    {
        for (int x = 0; x < SIZE; ++x)
        {
            const double alpha = image.getAlpha(x, y);
            if (alpha > 0.0 && alpha < 1.0)
            {
                ++edgeCount;
                Color minimum(3, 1.0);
                Color maximum(3, 0.0);
                for (int i = 0; i < 1024; ++i)
                {
                    if (const auto weights = getWeights(points, QPointF(x + (i % 32 + 0.5) / 32.0, y + (i / 32 + 0.5) / 32.0)))
                    {
                        const Color color = mix(colors, { weights->cbegin(), weights->cend() });
                        for (size_t j = 0; j < 3; ++j)
                        {
                            minimum[j] = std::min(minimum[j], color[j]);
                            maximum[j] = std::max(maximum[j], color[j]);
                        }
                    }
                }
                for (int j = 0; j < 3; ++j)
                {
                    // One step of the 32 x 32 points
                    const double tolerance = 0.15 / std::min(size, 10.0);
                    if (minimum[size_t(j)] > maximum[size_t(j)])
                    {
                        // No point is inside, only one of the samples
                        break;
                    }
                    QVERIFY(image.getValue(x, y, j) >= minimum[size_t(j)] - tolerance && image.getValue(x, y, j) <= maximum[size_t(j)] + tolerance);
                }
            }
        }
    }
    QVERIFY(edgeCount > 0);
}

void RasterShadingTest::triangleOrder()
{
    // The later triangle covers the earlier one, also where only its edge is in a pixel whose center it does not contain. The shape is the union of both.
    RasterTestMeshData mesh;
    const std::vector<std::pair<std::array<QPointF, 3>, Color>> triangles = { { { QPointF(20, 20), QPointF(120.125, 20), QPointF(20, 120.125) }, { 1, 0, 0 } }, { { QPointF(50.25, 0), QPointF(50.25, 200), QPointF(200, 100) }, { 0, 1, 0 } },
                                                                              { { QPointF(20, 20), QPointF(120.125, 20), QPointF(20, 120.125) }, { 0, 0, 1 } } };
    for (const auto& [points, color] : triangles)
    {
        for (const QPointF& point : points)
        {
            mesh.addFlag(0).addPoint(point).addColor(color);
        }
    }
    const Image image(writeMesh("/ShadingType 4 /ColorSpace /DeviceRGB", mesh, 3));
    const QString failure = compare(image, [&](double x, double y) -> std::optional<Color>
    {
        std::optional<Color> result;
        for (const auto& [points, color] : triangles)
        {
            result = getWeights(points, QPointF(x, y)) ? std::optional(color) : result;
        }
        return result;
    }, 1.0e-6, 0.12);
    QVERIFY2(failure.isEmpty(), qPrintable(failure));

    // Two equal triangles have the shape of one: x + y < 140.125 in the pixel is 1 - 0.875^2 / 2
    QVERIFY(std::abs(image.getAlpha(30, 109) - (1.0 - 0.5 * 0.875 * 0.875)) <= 2.0 / 64.0);

    // An edge of the upper one touches the pixels of the lower one: the center decides, 50.25 <= 50.5
    QCOMPARE(image.getValue(50, 130, 1), 1.0);
    QCOMPARE(image.getValue(50, 130, 0), 0.0);
}

void RasterShadingTest::functionOfMesh_data()
{
    QTest::addColumn<bool>("isPatch");
    QTest::newRow("triangle") << false;
    QTest::newRow("patch") << true;
}

void RasterShadingTest::functionOfMesh()
{
    // The parameter is interpolated, not the color: other values in all the corners
    QFETCH(bool, isPatch);
    const std::array<QPointF, 4> corners = { QPointF(20, 30), QPointF(20, 170), QPointF(180, 170), QPointF(180, 30) };
    const std::vector<Color> parameters = { { 0.0 }, { 0.3 }, { 1.0 }, { 0.6 } };
    RasterTestMeshData mesh;
    if (isPatch)
    {
        addPatch(mesh, getStraightPoints(corners), parameters);
    }
    else
    {
        for (size_t i = 0; i < 3; ++i)
        {
            mesh.addFlag(0).addPoint(corners[i]).addColor(parameters[i]);
        }
    }
    const Image image(writeMesh(QByteArray(isPatch ? "/ShadingType 6" : "/ShadingType 4") + " /ColorSpace /DeviceRGB" + getGradientFunction(), mesh, 1));
    const QString failure = compare(image, [&](double x, double y) -> std::optional<Color>
    {
        if (isPatch)
        {
            const double u = (x - 20.0) / 160.0;
            const double v = (y - 30.0) / 140.0;
            return u >= 0.0 && u <= 1.0 && v >= 0.0 && v <= 1.0 ? std::optional(getGradient(getPatchColor(parameters, u, v)[0])) : std::nullopt;
        }
        const std::optional<std::array<double, 3>> weights = getWeights({ corners[0], corners[1], corners[2] }, QPointF(x, y));
        return weights ? std::optional(getGradient((*weights)[1] * 0.3 + (*weights)[2])) : std::nullopt;
    }, 1.0e-4);
    QVERIFY2(failure.isEmpty(), qPrintable(failure));
}

void RasterShadingTest::latticeWithoutSeams()
{
    // Random lattices (8.7.4.5.6), whose outer vertices are out of the page: every pixel is whole inside, so an alpha shows no line between the triangles. The
    // coordinates have a coarse grid, so many vertices and edges go through the centers of the pixels. All the vertices have one color.
    for (unsigned int seed = 1; seed <= 6; ++seed)
    {
        std::mt19937 random(seed);
        constexpr int COUNT = 24;
        const double step = 260.0 / (COUNT - 1);
        RasterTestMeshData mesh(-64.0, seed % 2 == 0 ? 0.5 : 1.0 / 128.0);
        for (int i = 0; i < COUNT * COUNT; ++i)
        {
            const auto getShift = [&]() { return (double(random() % 1001) / 1000.0 - 0.5) * 0.9 * step; };
            const QPointF point(-30.0 + step * (i % COUNT) + getShift(), -30.0 + step * (i / COUNT) + getShift());
            mesh.addPoint(seed % 2 == 0 ? QPointF(std::round(2.0 * point.x()) / 2.0, std::round(2.0 * point.y()) / 2.0) : point).addColor({ 0.25, 0.5, 0.75 });
        }
        const Image image([&](RasterTestPage& page)
        {
            page.add(page.addState("/ca 0.5") + " gs " + page.addMeshShading("/ShadingType 5 /VerticesPerRow 24 /ColorSpace /DeviceRGB", mesh, 3, false) + " sh");
        });
        QVERIFY(image.errors.isEmpty());
        for (int y = 0; y < SIZE; ++y)
        {
            for (int x = 0; x < SIZE; ++x)
            {
                QVERIFY2(image.getAlpha(x, y) == 0.5 && std::abs(image.getValue(x, y, 0) - 0.25) < 1.0e-5, qPrintable(QString("Seed %1, pixel (%2, %3): %4").arg(seed).arg(x).arg(y).arg(image.getAlpha(x, y))));
            }
        }
    }
}

void RasterShadingTest::edgesNearCenters_data()
{
    // The distance of the edges from the centers of the pixels in thousandths of a pixel
    QTest::addColumn<int>("type");
    QTest::newRow("vertical") << 0;
    QTest::newRow("diagonal") << 1;
    QTest::newRow("slanted") << 2;
    QTest::newRow("random") << 3;
}

void RasterShadingTest::edgesNearCenters()
{
    // Every point of a mesh is in one of its triangles (8.7.4.5.5 - 8.7.4.5.7), so no pixel in it is transparent, however near the center of the pixel an edge is
    QFETCH(int, type);
    std::mt19937 random(1);

    // A lattice with the coordinates in thousandths: rows of three vertices, or a random grid
    const auto drawLattice = [](const std::vector<QPointF>& points, int columnCount, double shift)
    {
        return Page([&](RasterTestPage& page)
        {
            Bits bits;
            for (const QPointF& point : points)
            {
                bits.add(quint64(std::llround(point.x() * 1000.0)), 32).add(quint64(std::llround(point.y() * 1000.0)), 32).add(0, 8);
            }
            page.add(RasterTestPage::concat(QTransform::fromTranslate(-shift, -shift)) +
                     page.addResource("Shading", page.addStream("/ShadingType 5 /ColorSpace /DeviceGray /BitsPerCoordinate 32 /BitsPerComponent 8 /Decode [0 4294967.295 0 4294967.295 0 1] /VerticesPerRow " + QByteArray::number(columnCount), bits.getData())) + " sh");
        }).draw();
    };
    const auto countHoles = [](const std::vector<float>& values, int first, int last)
    {
        int count = 0;
        for (int y = first; y < last; ++y)
        {
            for (int x = first; x < last; ++x)
            {
                count += values[(size_t(y) * SIZE + size_t(x)) * 4 + 3] == 1.0f ? 0 : 1;
            }
        }
        return count;
    };

    for (int run = 0; run < (type == 3 ? 60 : type == 2 ? 44 : 11); ++run)
    {
        const double difference = (run % 11 - 5) / 1000.0;
        std::vector<QPointF> points;
        int columnCount = 3;
        switch (type)
        {
            case 0:
                points = { QPointF(20, 20), QPointF(100.5 + difference, 20), QPointF(180, 20), QPointF(20, 180), QPointF(100.5 + difference, 180), QPointF(180, 180) };
                break;

            case 1:
                columnCount = 2;
                points = { QPointF(20.0 + difference, 20.0 + difference), QPointF(180, 20.0 + difference), QPointF(20.0 + difference, 180), QPointF(180, 180) };
                break;

            case 2:
            {
                // The edge has a crossing at the distance from a center in each row, or in each second one; in both directions and orders of its ends
                const bool isHalf = run % 22 >= 11;
                const double begin = (isHalf ? 60.25 : 20.0) + difference;
                const double length = isHalf ? 80.0 : 160.0;
                points = { QPointF(18, 20), QPointF(begin, 20), QPointF(182, 20), QPointF(18, 180), QPointF(begin + length, 180), QPointF(182, 180) };
                if (run >= 22)
                {
                    std::for_each(points.begin(), points.end(), [](QPointF& point) { point.setY(200.0 - point.y()); });
                }
                break;
            }

            default:
                columnCount = 6;
                for (int i = 0; i < 36; ++i)
                {
                    const double step = std::pow(10.0, run % 4);
                    const auto getNumber = [&](int position) { return 14.0 + 34.0 * position + (int(random() % 16001) - 8000) / 1000.0; };
                    points.push_back(QPointF(std::round(getNumber(i % 6) * step) / step, std::round(getNumber(i / 6) * step) / step));
                }
                break;
        }

        // Also far from the origin
        for (const double shift : { 0.0, 1000000.0 })
        {
            std::vector<QPointF> moved = points;
            std::for_each(moved.begin(), moved.end(), [shift](QPointF& point) { point += QPointF(shift, shift); });
            const int holeCount = countHoles(drawLattice(moved, columnCount, shift), type == 3 ? 40 : 25, type == 3 ? 160 : 175);
            QVERIFY2(holeCount == 0, qPrintable(QString("%1 pixels, run %2, shift %3").arg(holeCount).arg(run).arg(shift)));
        }
    }
}

void RasterShadingTest::edgeOfMesh()
{
    // The edge against the background has the area of the pixel by 64 samples: each of 64 columns and rows has one, so a vertical or horizontal edge has
    // an error under 1 / 64
    for (int i = 0; i < 16; ++i)
    {
        const double part = i / 16.0 + 1.0 / 128.0;
        RasterTestMeshData mesh(0.0, 1.0 / 128.0);
        for (const QPointF& point : { QPointF(50.0 + part, 60.0 + part), QPointF(150.0 + part, 60.0 + part), QPointF(50.0 + part, 160.0 + part), QPointF(150.0 + part, 160.0 + part) })
        {
            mesh.addPoint(point).addColor({ 1.0, 0.0, 0.0 });
        }
        const Image image(writeMesh("/ShadingType 5 /VerticesPerRow 2 /ColorSpace /DeviceRGB", mesh, 3, false));
        QVERIFY(image.errors.isEmpty());
        QVERIFY(std::abs(image.getAlpha(50, 100) - (1.0 - part)) <= 1.0 / 64.0);
        QVERIFY(std::abs(image.getAlpha(150, 100) - part) <= 1.0 / 64.0);
        QVERIFY(std::abs(image.getAlpha(100, 60) - (1.0 - part)) <= 1.0 / 64.0);
        QVERIFY(std::abs(image.getAlpha(100, 160) - part) <= 1.0 / 64.0);
        QVERIFY(std::abs(image.getAlpha(50, 60) - (1.0 - part) * (1.0 - part)) <= 3.0 / 64.0);
        QCOMPARE(image.getAlpha(49, 100), 0.0);
        QCOMPARE(image.getAlpha(151, 100), 0.0);
        QCOMPARE(image.getAlpha(51, 61), 1.0);
        QCOMPARE(image.getAlpha(149, 159), 1.0);
    }

    // Exactly: an edge that takes only 1/32 of a pixel has two of 64 columns of the samples
    RasterTestMeshData mesh(0.0, 1.0 / 128.0);
    for (const QPointF& point : { QPointF(50.03125, 60.96875), QPointF(150.03125, 60.96875), QPointF(50.03125, 160.96875), QPointF(150.03125, 160.96875) })
    {
        mesh.addPoint(point).addColor({ 1.0, 0.0, 0.0 });
    }
    const Image image(writeMesh("/ShadingType 5 /VerticesPerRow 2 /ColorSpace /DeviceRGB", mesh, 3, false));
    QCOMPARE(image.getAlpha(50, 100), 62.0 / 64.0);
    QCOMPARE(image.getAlpha(150, 100), 2.0 / 64.0);
    QCOMPARE(image.getAlpha(100, 60), 2.0 / 64.0);
    QCOMPARE(image.getAlpha(100, 160), 62.0 / 64.0);

    // Also an odd number of the columns and rows
    for (const int count : { 1, 3, 33, 63 })
    {
        const double part = count / 64.0;
        RasterTestMeshData oddMesh(0.0, 1.0 / 128.0);
        for (const QPointF& point : { QPointF(50.0 + part, 60.0 + part), QPointF(150.0 + part, 60.0 + part), QPointF(50.0 + part, 160.0 + part), QPointF(150.0 + part, 160.0 + part) })
        {
            oddMesh.addPoint(point).addColor({ 1.0, 0.0, 0.0 });
        }
        const Image oddImage(writeMesh("/ShadingType 5 /VerticesPerRow 2 /ColorSpace /DeviceRGB", oddMesh, 3, false));
        QCOMPARE(oddImage.getAlpha(50, 100), 1.0 - part);
        QCOMPARE(oddImage.getAlpha(150, 100), part);
        QCOMPARE(oddImage.getAlpha(100, 60), 1.0 - part);
        QCOMPARE(oddImage.getAlpha(100, 160), part);
    }
}

void RasterShadingTest::edgeInCenter_data()
{
    QTest::addColumn<double>("difference");
    QTest::addColumn<bool>("isBlueFirst");
    for (const bool isBlueFirst : { false, true })
    {
        const char* order = isBlueFirst ? "blue under red" : "red under blue";
        QTest::addRow("left, %s", order) << -0.0004 << isBlueFirst;
        QTest::addRow("in the center, %s", order) << 0.0 << isBlueFirst;
        QTest::addRow("right, %s", order) << 0.0004 << isBlueFirst;
    }
}

void RasterShadingTest::edgeInCenter()
{
    // The common edge of a black (red) and of a white (blue) square goes nearly through the centers of the pixels 100: its side decides, not the rounded position. An
    // overlap would be seen only when the wrong one is the upper one, so both orders are tested.
    QFETCH(double, difference);
    QFETCH(bool, isBlueFirst);
    Bits bits;
    const auto addTriangle = [&bits](const std::array<QPointF, 3>& points, int color)
    {
        for (const QPointF& point : points)
        {
            bits.add(0, 8).add(quint64(std::llround(point.x() / 256.0 * 4294967296.0)), 32).add(quint64(std::llround(point.y() / 256.0 * 4294967296.0)), 32).add(quint64(color), 8);
        }
    };
    const double x = 100.5 + difference;
    for (const bool isBlue : { isBlueFirst, !isBlueFirst })
    {
        const double side = isBlue ? 180 : 20;
        addTriangle({ QPointF(side, 20), QPointF(x, 20), QPointF(x, 180) }, isBlue ? 255 : 0);
        addTriangle({ QPointF(side, 20), QPointF(x, 180), QPointF(side, 180) }, isBlue ? 255 : 0);
    }
    const Image image([&bits](RasterTestPage& page)
    {
        page.add(page.addResource("Shading", page.addStream("/ShadingType 4 /ColorSpace /DeviceGray /BitsPerCoordinate 32 /BitsPerComponent 8 /BitsPerFlag 8 /Decode [0 255.99999994039536 0 255.99999994039536 0 1]", bits.getData())) + " sh");
    });
    QVERIFY(image.errors.isEmpty());
    const double expected = difference > 0.0 ? 0.0 : difference < 0.0 ? 1.0 : image.getValue(100, 100, 0);
    QVERIFY(expected == 0.0 || expected == 1.0);
    for (int y = 21; y < 179; ++y)
    {
        QCOMPARE(image.getAlpha(100, y), 1.0);
        QCOMPARE(image.getValue(99, y, 0), 0.0);
        QCOMPARE(image.getValue(100, y, 0), expected);
        QCOMPARE(image.getValue(101, y, 0), 1.0);
    }
}

void RasterShadingTest::foldEdges_data()
{
    QTest::addColumn<bool>("isAlongV");
    QTest::addColumn<bool>("isMirrored");
    QTest::newRow("fold in v") << true << false;
    QTest::newRow("fold in v, mirrored") << true << true;
    QTest::newRow("fold in u") << false << false;
    QTest::newRow("fold in u, mirrored") << false << true;
}

void RasterShadingTest::foldEdges()
{
    // The patch goes from 100 over the largest value and back over the least one to 100, both are inside of it and are folds without any outer curve. The folds are smooth
    // edges too: the shape is the covered part of the pixel. The triangles of the grid are at most 3/32 of a pixel from the surface.
    QFETCH(bool, isAlongV);
    QFETCH(bool, isMirrored);
    const std::array<double, 4> fold = { 100.0, 320.0, -120.5, 100.0 };
    RasterTestMeshData mesh(-256.0, 1.0 / 64.0);
    addPatch(mesh, getTensorPoints([&](int column, int row)
    {
        const double folded = fold[size_t(isAlongV ? row : column)];
        const int step = isAlongV ? column : row;
        const double straight = 25.0 + 50.0 * (isMirrored ? 3 - step : step);
        return isAlongV ? QPointF(straight, folded) : QPointF(folded, straight);
    }), getCornerColors());
    const Image image(writeMesh("/ShadingType 7 /ColorSpace /DeviceRGB", mesh, 3));
    QVERIFY(image.errors.isEmpty());
    double minimum = 200.0;
    double maximum = 0.0;
    for (int i = 0; i <= 10000; ++i)
    {
        minimum = std::min(minimum, bernstein(fold, i / 10000.0));
        maximum = std::max(maximum, bernstein(fold, i / 10000.0));
    }
    const int first = int(std::floor(minimum));
    const int last = int(std::floor(maximum));
    const double firstPart = first + 1 - minimum;
    const double lastPart = maximum - last;
    QVERIFY2(firstPart > 0.25 && firstPart < 0.75 && lastPart > 0.25 && lastPart < 0.75, qPrintable(QString("%1 %2").arg(minimum).arg(maximum)));
    for (int i = 30; i < 170; ++i)
    {
        const auto getAlpha = [&](int position) { return isAlongV ? image.getAlpha(i, position) : image.getAlpha(position, i); };
        QCOMPARE(getAlpha(first - 1), 0.0);
        QVERIFY2(std::abs(getAlpha(first) - firstPart) < 0.13, qPrintable(QString("%1: %2, expected %3").arg(i).arg(getAlpha(first)).arg(firstPart)));
        QCOMPARE(getAlpha(first + 1), 1.0);
        QCOMPARE(getAlpha(last - 1), 1.0);
        QVERIFY2(std::abs(getAlpha(last) - lastPart) < 0.13, qPrintable(QString("%1: %2, expected %3").arg(i).arg(getAlpha(last)).arg(lastPart)));
        QCOMPARE(getAlpha(last + 1), 0.0);
    }
}

void RasterShadingTest::oneCurvedSide_data()
{
    // The shifts of both control points: the curve is symmetric, or it is bent only at one end (the second difference of the points is zero at the other one)
    QTest::addColumn<int>("side");
    QTest::addColumn<QPoint>("shifts");
    for (int side = 0; side < 4; ++side)
    {
        QTest::addRow("side %d", side) << side << QPoint(1, 1);
        QTest::addRow("side %d, the first point", side) << side << QPoint(1, 0);
        QTest::addRow("side %d, the second point", side) << side << QPoint(0, 1);
        QTest::addRow("side %d, bent at the end", side) << side << QPoint(1, 2);
        QTest::addRow("side %d, bent at the beginning", side) << side << QPoint(2, 1);
    }
}

void RasterShadingTest::oneCurvedSide()
{
    // A square with one curved side, the opposite one is a line: a control point moved by c adds the area c / 4 * 120 to 120 * 120. The error of the curve is under 1/32
    // of a pixel, so that of the area is under 2/3 * 120 / 32 = 2.5.
    QFETCH(int, side);
    QFETCH(QPoint, shifts);
    for (const double bend : { 0.3, 0.7, 1.0, 1.5, 2.0, 3.0, 4.0, 5.0, 6.0, 8.0, 13.0 })
    {
        const std::array<QPointF, 4> corners = { QPointF(40.25, 40.25), QPointF(40.25, 160.25), QPointF(160.25, 160.25), QPointF(160.25, 40.25) };
        const std::array<QPointF, 4> directions = { QPointF(-1, 0), QPointF(0, 1), QPointF(1, 0), QPointF(0, -1) };
        std::vector<QPointF> points = getStraightPoints(corners);
        points[size_t(3 * side + 1)] += bend * shifts.x() * directions[size_t(side)];
        points[size_t(3 * side + 2)] += bend * shifts.y() * directions[size_t(side)];
        RasterTestMeshData mesh;
        addPatch(mesh, points, getCornerColors());
        const Image image(writeMesh("/ShadingType 6 /ColorSpace /DeviceRGB", mesh, 3));
        QVERIFY(image.errors.isEmpty());
        double area = 0.0;
        for (int y = 0; y < SIZE; ++y)
        {
            for (int x = 0; x < SIZE; ++x)
            {
                area += image.getAlpha(x, y);
            }
        }
        const double expected = 120.0 * 120.0 + 0.25 * (shifts.x() + shifts.y()) * bend * 120.0;
        QVERIFY2(std::abs(area - expected) < 3.0, qPrintable(QString("%1: %2, expected %3").arg(bend).arg(area).arg(expected)));
    }
}

void RasterShadingTest::itemsOfMoreTiles()
{
    // The rows of a source over four tiles, as in the cells of a pattern: a small triangle in each tile and one in all of them, which is under them
    RasterTestMeshData mesh;
    const auto addTriangle = [&mesh](double x, double y, double size, const Color& color)
    {
        for (const QPointF& point : { QPointF(x, y), QPointF(x + size, y), QPointF(x, y - size) })
        {
            mesh.addFlag(0).addPoint(QPointF(point.x(), 200.0 - point.y())).addColor(color);
        }
    };
    addTriangle(90, 170, 80, { 0, 0, 1 });
    for (const QPoint& corner : { QPoint(100, 120), QPoint(140, 120), QPoint(100, 150), QPoint(140, 150) })
    {
        addTriangle(corner.x(), corner.y(), 10, { 1, 0, 0 });
    }
    const Page page(writeMesh("/ShadingType 4 /ColorSpace /DeviceRGB", mesh, 3), QSize(200, 200), 64);
    const RasterTestRow values = getSourceRows(page, 0, QPointF(), QPoint(96, 96));

    // The planes have the complements of the components
    const auto getRed = [&values](int x, int y) { return 1.0f - values[size_t(SOURCE_ROWS * SOURCE_ROWS + (y - 96) * SOURCE_ROWS + x - 96)]; };
    QVERIFY(getRed(102, 117) == 1.0f && getRed(142, 117) == 1.0f && getRed(102, 147) == 1.0f && getRed(142, 147) == 1.0f);
    QVERIFY(getRed(98, 140) == 0.0f && values[size_t((140 - 96) * SOURCE_ROWS + 98 - 96)] == 1.0f);
}

void RasterShadingTest::movedOverTile_data()
{
    // The triangle ends at 63.9 pixels from the left or from the top side, moved by a quarter it ends in the next tile
    QTest::addColumn<QPointF>("offset");
    QTest::newRow("to the right") << QPointF(0.25, 0);
    QTest::newRow("down") << QPointF(0, 0.25);
}

void RasterShadingTest::movedOverTile()
{
    QFETCH(QPointF, offset);
    const bool isRight = offset.x() > 0.0;
    RasterTestMeshData mesh(0.0, 1.0 / 320.0);
    for (const QPointF& point : { QPointF(10, 10), QPointF(10, 60), QPointF(63.9, 10), QPointF(63.9, 60) })
    {
        mesh.addPoint(isRight ? point : QPointF(point.y(), 200.0 - point.x())).addColor({ 1.0, 0.0, 0.0 });
    }
    const Page page(writeMesh("/ShadingType 5 /VerticesPerRow 2 /ColorSpace /DeviceRGB", mesh, 3, false), QSize(200, 200), 64);
    const RasterTestRow values = getSourceRows(page, 0, offset, isRight ? QPoint(64, 128) : QPoint(0, 64));

    // 63.9 + 0.25 = 64.15 in the first column, or in the first row
    const size_t pixel = isRight ? 64 * 30 : 30;
    QVERIFY2(std::abs(values[pixel] - 0.15f) < 0.02f, qPrintable(QString::number(values[pixel])));
}

void RasterShadingTest::flatPatch()
{
    // A patch with straight parallel edges has exactly the bilinear colors of (u, v). The corners in all four orders and both orientations.
    const std::array<QPointF, 4> square = { QPointF(30.25, 20.5), QPointF(50.25, 150.5), QPointF(170.25, 160.5), QPointF(150.25, 30.5) };
    for (size_t first = 0; first < 4; ++first)
    {
        for (const bool isReversed : { false, true })
        {
            std::array<QPointF, 4> corners;
            for (size_t i = 0; i < 4; ++i)
            {
                corners[i] = square[(first + (isReversed ? 4 - i : i)) % 4];
            }
            RasterTestMeshData mesh(0.0, 1.0 / 192.0);
            addPatch(mesh, getStraightPoints(corners), getCornerColors());
            const QPointF alongV = corners[1] - corners[0];
            const QPointF alongU = corners[3] - corners[0];
            const double determinant = alongU.x() * alongV.y() - alongU.y() * alongV.x();
            const QString failure = compare(Image(writeMesh("/ShadingType 6 /ColorSpace /DeviceRGB", mesh, 3)), [&](double x, double y) -> std::optional<Color>
            {
                const QPointF point = QPointF(x, y) - corners[0];
                const double u = (point.x() * alongV.y() - point.y() * alongV.x()) / determinant;
                const double v = (alongU.x() * point.y() - alongU.y() * point.x()) / determinant;
                return u >= 0.0 && u <= 1.0 && v >= 0.0 && v <= 1.0 ? std::optional(getPatchColor(getCornerColors(), u, v)) : std::nullopt;
            }, 2.0e-4);
            QVERIFY2(failure.isEmpty(), qPrintable(failure));
        }
    }
}

void RasterShadingTest::curvedPatch()
{
    // x = 20 + 160 u, the lower edge is y = b(u) and the upper one y = t(u), so a point has v = (y - b(u)) / (t(u) - b(u)). The surface is at most 1/8 of a pixel from
    // the triangles, the colors change by 1 / 50 in a pixel.
    const std::array<double, 4> lower = { 20, 90, -30, 40 };
    const std::array<double, 4> upper = { 120, 240, 60, 170 };
    std::vector<QPointF> points = getStraightPoints({ QPointF(20, 20), QPointF(20, 120), QPointF(180, 170), QPointF(180, 40) });
    points[4] = QPointF(20 + 160.0 / 3.0, upper[1]);
    points[5] = QPointF(20 + 320.0 / 3.0, upper[2]);
    points[10] = QPointF(20 + 320.0 / 3.0, lower[2]);
    points[11] = QPointF(20 + 160.0 / 3.0, lower[1]);
    RasterTestMeshData mesh(-64.0, 1.0 / 192.0);
    addPatch(mesh, points, getCornerColors());
    const QString failure = compare(Image(writeMesh("/ShadingType 6 /ColorSpace /DeviceRGB", mesh, 3)), [&](double x, double y) -> std::optional<Color>
    {
        const double u = (x - 20.0) / 160.0;
        const double bottom = bernstein(lower, u);
        const double v = (y - bottom) / (bernstein(upper, u) - bottom);
        return u >= 0.0 && u <= 1.0 && v >= 0.0 && v <= 1.0 ? std::optional(getPatchColor(getCornerColors(), u, v)) : std::nullopt;
    }, 0.0025, 0.12);
    QVERIFY2(failure.isEmpty(), qPrintable(failure));
}

void RasterShadingTest::twistedPatch()
{
    // Straight edges that are not parallel: the bilinear mapping S(u, v), whose inverse is a quadratic equation. No edge is curved, only the inside.
    const std::array<QPointF, 4> corners = { QPointF(20, 30), QPointF(60, 180), QPointF(185, 120), QPointF(150, 10) };
    RasterTestMeshData mesh(0.0, 1.0 / 192.0);
    addPatch(mesh, getStraightPoints(corners), getCornerColors());
    const QPointF a = corners[0];
    const QPointF b = corners[3] - corners[0];
    const QPointF c = corners[1] - corners[0];
    const QPointF d = corners[0] - corners[1] + corners[2] - corners[3];
    const auto product = [](const QPointF& p, const QPointF& q) { return p.x() * q.y() - p.y() * q.x(); };
    const QString failure = compare(Image(writeMesh("/ShadingType 6 /ColorSpace /DeviceRGB", mesh, 3)), [&](double x, double y) -> std::optional<Color>
    {
        // p = a + u b + v c + u v d, so (p - a - v c) x (b + v d) = 0
        const QPointF p = QPointF(x, y) - a;
        const double k2 = -product(c, d);
        const double k1 = product(p, d) - product(c, b);
        const double k0 = product(p, b);
        const double root = std::sqrt(std::max(k1 * k1 - 4.0 * k2 * k0, 0.0));
        for (const double v : { (-k1 + root) / (2.0 * k2), (-k1 - root) / (2.0 * k2) })
        {
            const QPointF direction = b + v * d;
            const double u = QPointF::dotProduct(p - v * c, direction) / QPointF::dotProduct(direction, direction);
            if (u >= 0.0 && u <= 1.0 && v >= 0.0 && v <= 1.0)
            {
                return getPatchColor(getCornerColors(), u, v);
            }
        }
        return std::nullopt;
    }, 0.0025);
    QVERIFY2(failure.isEmpty(), qPrintable(failure));
}

void RasterShadingTest::foldedPatch_data()
{
    QTest::addColumn<bool>("isAlongV");
    QTest::addColumn<bool>("isTurned");
    QTest::addColumn<double>("tilt");
    QTest::newRow("fold in v") << true << false << 0.0;
    QTest::newRow("fold in v, turned") << true << true << 0.0;
    QTest::newRow("fold in u") << false << false << 0.0;
    QTest::newRow("fold in u, turned") << false << true << 0.0;

    // The parts have a very little different v, the largest one is where u is the least
    QTest::newRow("fold in u, tilted") << false << false << 0.0625;
    QTest::newRow("fold in u, tilted and turned") << false << true << 0.0625;
    QTest::newRow("fold in u, tilted to the other side") << false << false << -0.0625;
}

void RasterShadingTest::foldedPatch()
{
    // One coordinate of the patch goes there, back and there again, so up to three points lie on each other. The one with the largest v is seen; in the fold in u all
    // of them have the same v, so the one with the largest u (8.7.4.5.7). The color is (v, u, 0).
    QFETCH(bool, isAlongV);
    QFETCH(bool, isTurned);
    QFETCH(double, tilt);
    constexpr double START = 25.625;
    const QTransform matrix = isTurned ? QTransform(0.8, 0.6, -0.6, 0.8, 70, -10) : QTransform();
    const QTransform inverse = matrix.inverted();
    const std::array<double, 4> fold = { 40.0, 240.0, 0.0, 130.0 };
    const auto getPoint = [&](int column, int row) { return isAlongV ? QPointF(START + 40.0 * column, fold[size_t(row)]) : QPointF(fold[size_t(column)], START + 40.0 * row + tilt * column); };
    const std::array<double, 4> reversedFold = { fold[3], fold[2], fold[1], fold[0] };
    const auto solve = [&](double value) -> std::optional<double>
    {
        const std::optional<double> parameter = solveLargest(tilt > 0.0 ? reversedFold : fold, value);
        return parameter && tilt > 0.0 ? 1.0 - *parameter : parameter;
    };
    RasterTestMeshData mesh;
    addPatch(mesh, getTensorPoints(getPoint), { { 0, 0, 0 }, { 1, 0, 0 }, { 1, 1, 0 }, { 0, 1, 0 } });
    const Image image([&](RasterTestPage& page) { page.add(RasterTestPage::concat(matrix) + page.addMeshShading("/ShadingType 7 /ColorSpace /DeviceRGB", mesh, 3) + " sh"); });
    QVERIFY(image.errors.isEmpty());

    int count = 0;
    for (int y = 0; y < SIZE; ++y)
    {
        for (int x = 0; x < SIZE; ++x)
        {
            const QPointF point = inverse.map(QPointF(x + 0.5, y + 0.5));
            const double folded = isAlongV ? point.y() : point.x();
            const std::optional<double> parameter = solve(folded);
            const double straight = ((isAlongV ? point.x() : point.y()) - START - 3.0 * tilt * parameter.value_or(0.0)) / 120.0;
            if (straight < 0.01 || straight > 0.99 || !parameter)
            {
                continue;
            }

            // Not in the pixels, where another part begins or ends, or where the parameter changes too fast
            const auto lower = solve(folded - 0.8);
            const auto upper = solve(folded + 0.8);
            if (!lower || !upper || std::abs(*lower - *upper) > 0.04)
            {
                continue;
            }
            ++count;
            QCOMPARE(image.getAlpha(x, y), 1.0);
            const double expectedV = isAlongV ? *parameter : straight;
            const double expectedU = isAlongV ? straight : *parameter;
            QVERIFY2(std::abs(image.getValue(x, y, 0) - expectedV) < 0.006 && std::abs(image.getValue(x, y, 1) - expectedU) < 0.006,
                     qPrintable(QString("(%1, %2): %3 %4, expected %5 %6").arg(x).arg(y).arg(image.getValue(x, y, 0)).arg(image.getValue(x, y, 1)).arg(expectedV).arg(expectedU)));
        }
    }
    QVERIFY(count > 8000);

    if (isAlongV && !isTurned)
    {
        // The pixels of the side u = 0 have the center out of the patch, all its parts only touch them: the topmost one gives the color here too
        int touchedCount = 0;
        for (int y = 0; y < SIZE; ++y)
        {
            const auto lower = solve(y - 0.3);
            const auto upper = solve(y + 1.3);
            if (lower && upper && std::abs(*lower - *upper) < 0.04)
            {
                ++touchedCount;
                QVERIFY(image.getAlpha(25, y) > 0.3 && image.getAlpha(25, y) < 0.45);
                QVERIFY2(std::abs(image.getValue(25, y, 0) - solve(y + 0.5).value()) < 0.02, qPrintable(QString("%1: %2").arg(y).arg(image.getValue(25, y, 0))));
            }
        }
        QVERIFY(touchedCount > 80);
    }
}

void RasterShadingTest::symmetricFold()
{
    // S(u, v) = (20 + 80 (u + v), 30.4 + 150 (u - v)^2), so S(u, v) = S(v, u): the patch is folded along its diagonal, and the point with the larger v is seen,
    // although it has the smaller u (8.7.4.5.7). The color is (u, v, 0). The patch has the outer curves on one side and the fold on the other one.
    RasterTestMeshData mesh(-32.0, 1.0 / 128.0);
    addPatch(mesh, getTensorPoints([](int column, int row)
    {
        // The control values of t^2 are 0, 0, 1/3 and 1, those of t are 0, 1/3, 2/3 and 1
        constexpr std::array<double, 4> SQUARE = { 0.0, 0.0, 1.0 / 3.0, 1.0 };
        return QPointF(20.0 + 80.0 * (column + row) / 3.0, 30.4 + 150.0 * (SQUARE[size_t(column)] + SQUARE[size_t(row)] - 2.0 * column * row / 9.0));
    }), { { 0, 0, 0 }, { 0, 1, 0 }, { 1, 1, 0 }, { 1, 0, 0 } });
    const Image image(writeMesh("/ShadingType 7 /ColorSpace /DeviceRGB", mesh, 3));
    const QString failure = compare(image, [](double x, double y) -> std::optional<Color>
    {
        const double sum = (x - 20.0) / 80.0;
        const double square = (y - 30.4) / 150.0;
        if (square < 0.0 || std::sqrt(square) > std::min(sum, 2.0 - sum))
        {
            return std::nullopt;
        }
        return Color{ 0.5 * (sum - std::sqrt(square)), 0.5 * (sum + std::sqrt(square)), 0.0 };
    }, 0.03, 0.12);
    QVERIFY2(failure.isEmpty(), qPrintable(failure));

    // Also in the pixels that are only touched by the outer curves. In the fold itself, where u is nearly v, there is only one point.
    for (int y = 0; y < SIZE; ++y)
    {
        for (int x = 0; x < SIZE; ++x)
        {
            const double u = image.getValue(x, y, 0);
            const double v = image.getValue(x, y, 1);
            QVERIFY2(image.getAlpha(x, y) == 0.0 || v > u - 0.05, qPrintable(QString("(%1, %2): %3 %4, alpha %5").arg(x).arg(y).arg(u).arg(v).arg(image.getAlpha(x, y))));
        }
    }
}

void RasterShadingTest::touchedFold_data()
{
    QTest::addColumn<double>("side");
    QTest::addColumn<double>("skew");
    QTest::addColumn<double>("tilt");
    QTest::addColumn<bool>("isTransposed");
    for (const bool isTransposed : { false, true })
    {
        const char* direction = isTransposed ? "horizontal" : "vertical";
        for (const double side : { 25.7, 25.6, 25.9 })
        {
            for (const double skew : { 0.0, 0.17, 0.5 })
            {
                QTest::addRow("%s, side %.1f, skew %.2f", direction, side, skew) << side << skew << 0.0 << isTransposed;
            }
            for (const double tilt : { 0.0625, -0.0625 })
            {
                QTest::addRow("%s, side %.1f, tilt %.4f", direction, side, tilt) << side << 0.0 << tilt << isTransposed;
            }
        }
    }
}

void RasterShadingTest::touchedFold()
{
    // The sides u = 0 and u = 1 are one line, from which both sheets go to the right. The parameter v of both of them is the same in each point of the line, so the sheet
    // with the larger u is above (8.7.4.5.7), also in the pixels whose center is not covered. With a tilt, one of the sides is shifted along the line by less than a quarter of a
    // pixel, and its sheet has the larger v there. The color is u. A transposed patch has x and y exchanged, so v changes along x.
    QFETCH(double, side);
    QFETCH(double, skew);
    QFETCH(double, tilt);
    QFETCH(bool, isTransposed);
    constexpr std::array<double, 4> COLUMNS = { 0.0, 220.0, 20.0, 0.0 };
    constexpr std::array<double, 4> ROWS = { 0.0, 20.0, 120.0, 150.0 };
    const auto getPoint = [&](int column, int row) { const double x = side + COLUMNS[size_t(column)]; const QPointF point(x, 25.0 + ROWS[size_t(row)] + skew * (x - 25.0) + tilt * column); return isTransposed ? point.transposed() : point; };
    RasterTestMeshData mesh(-32.0, 1.0 / 128.0);
    addPatch(mesh, getTensorPoints(getPoint), { { 0, 0, 0 }, { 0, 0, 0 }, { 1, 1, 1 }, { 1, 1, 1 } });
    const Image image(writeMesh("/ShadingType 7 /ColorSpace /DeviceRGB", mesh, 3));
    QVERIFY(image.errors.isEmpty());
    for (int y = 40; y < 170; ++y)
    {
        // The area of the pixel to the right of the line
        const QPoint pixel = isTransposed ? QPoint(y, 25) : QPoint(25, y);
        const double alpha = image.getAlpha(pixel.x(), pixel.y());
        const double u = image.getValue(pixel.x(), pixel.y(), 0);
        QVERIFY2(std::abs(alpha - (26.0 - side)) < 0.05, qPrintable(QString("alpha %1 in the row %2").arg(alpha).arg(y)));
        QVERIFY2((u > 0.5) == (tilt <= 0.0), qPrintable(QString("u = %1 in the row %2").arg(u).arg(y)));
    }
}

void RasterShadingTest::touchedClosedPatches_data()
{
    // The control values of x along u and of y along v, the matrix, the number of the same patches over each other and the number of the pixels, in which a fold ends in the outer
    // curve. The sheets have no common point near the touched one, to which both could be moved, so the lower one can be seen in the touched part of the pixel.
    QTest::addColumn<QList<double>>("columns");
    QTest::addColumn<QList<double>>("rows");
    QTest::addColumn<QTransform>("matrix");
    QTest::addColumn<int>("count");
    QTest::addColumn<int>("foldCount");
    const QList<double> closed = { 25.7, 245.7, 45.7, 25.7 };
    const QList<double> closedRows = { 30.3, 250.3, 70.3, 30.3 };
    const QList<double> straight = { 30.3, 73.3, 116.3, 160.3 };
    const QList<double> folded = { 25.7, 275.7, -49.3, 138.2 };
    for (const auto& [name, matrix] : { std::pair("", QTransform()), std::pair(", skew", QTransform(1.0, 0.3, 0.0, 1.0, 0.0, -7.7)), std::pair(", turned", QTransform(0.8, 0.6, -0.6, 0.8, 70.0, -20.0)), std::pair(", turned back", QTransform(0.8, -0.6, 0.6, 0.8, -20.0, 90.0)) })
    {
        QTest::addRow("closed in both%s", name) << closed << closedRows << matrix << 1 << 0;
        QTest::addRow("u there and back%s", name) << folded << straight << matrix << 1 << (name == QString(", turned") ? 1 : 0);
        QTest::addRow("two closed ones%s", name) << closed << straight << matrix << 2 << 0;
    }
}

void RasterShadingTest::touchedClosedPatches()
{
    // In the space of the patch, x is a polynomial of u and y is one of v, so up to nine points of the surface are in one point: that with the largest v and then with the largest u
    // is seen (8.7.4.5.7), also in a pixel whose center is not covered. The color is (u, v, number of the patch).
    QFETCH(QList<double>, columns);
    QFETCH(QList<double>, rows);
    QFETCH(QTransform, matrix);
    QFETCH(int, count);
    QFETCH(int, foldCount);
    const QTransform inverse = matrix.inverted();
    const std::array<double, 4> columnValues = { columns[0], columns[1], columns[2], columns[3] };
    const std::array<double, 4> rowValues = { rows[0], rows[1], rows[2], rows[3] };
    RasterTestMeshData mesh(-128.0, 1.0 / 128.0);
    for (int i = 0; i < count; ++i)
    {
        const double number = i;
        addPatch(mesh, getTensorPoints([&](int column, int row) { return matrix.map(QPointF(columnValues[size_t(column)], rowValues[size_t(row)])); }), { { 0, 0, number }, { 0, 1, number }, { 1, 1, number }, { 1, 0, number } });
    }
    const Image image(writeMesh("/ShadingType 7 /ColorSpace /DeviceRGB", mesh, 3));
    QVERIFY(image.errors.isEmpty());
    int touchedCount = 0;
    int foundFoldCount = 0;

    // The first fold, it is the greatest x in the first half of the curve
    double lowerFold = columnValues[0];
    for (int i = 0; i <= 5000; ++i)
    {
        const double t = i * 1.0e-4;
        const double s = 1.0 - t;
        lowerFold = std::max(lowerFold, s * s * s * columnValues[0] + 3.0 * s * s * t * columnValues[1] + 3.0 * s * t * t * columnValues[2] + t * t * t * columnValues[3]);
    }
    for (int y = 0; y < SIZE; ++y)
    {
        for (int x = 0; x < SIZE; ++x)
        {
            if (image.getAlpha(x, y) == 0.0)
            {
                continue;
            }

            // The parameters in the points of the pixel, where there is just one part of the polynomials
            const auto getRange = [](const std::array<double, 4>& values, double first, double last) -> std::optional<std::pair<double, double>>
            {
                const auto begin = solveLargest(values, first);
                const auto end = solveLargest(values, last);
                return begin && end && std::abs(*begin - *end) < 0.1 ? std::optional(std::minmax(*begin, *end)) : std::nullopt;
            };
            const QRectF pixel = inverse.mapRect(QRectF(x, y, 1, 1));
            const std::optional<std::pair<double, double>> rangeU = getRange(columnValues, std::max(pixel.left(), 25.71), pixel.right());
            const std::optional<std::pair<double, double>> rangeV = getRange(rowValues, std::max(pixel.top(), 30.31), pixel.bottom());
            constexpr double TOLERANCE = 0.02;
            const double u = image.getValue(x, y, 0);
            const double v = image.getValue(x, y, 1);
            touchedCount += image.getAlpha(x, y) < 0.5 ? 1 : 0;
            const QString message = QString("(%1, %2): %3 %4, alpha %5").arg(x).arg(y).arg(u).arg(v).arg(image.getAlpha(x, y));
            const bool isRightU = !rangeU || (u > rangeU->first - TOLERANCE && u < rangeU->second + TOLERANCE);
            if (!isRightU && image.getAlpha(x, y) < 0.5 && lowerFold > pixel.left() && lowerFold < pixel.right())
            {
                ++foundFoldCount;
                continue;
            }
            QVERIFY2(isRightU, qPrintable(message));
            QVERIFY2(!rangeV || (v > rangeV->first - TOLERANCE && v < rangeV->second + TOLERANCE), qPrintable(message));
            QVERIFY2(std::abs(image.getValue(x, y, 2) - (count - 1)) < 1.0e-6, qPrintable(message));
        }
    }
    QVERIFY(touchedCount > 100);
    QVERIFY(foundFoldCount <= foldCount);
}

void RasterShadingTest::equalV_data()
{
    QTest::addColumn<bool>("isGrowing");
    QTest::newRow("slope of the lines grows with v") << true;
    QTest::newRow("slope of the lines falls with v") << false;
}

void RasterShadingTest::equalV()
{
    // With q = 4 u (1 - u): S(u, v) = (30 + 140 q, 30 + 55 (v + v^2) + 30 q (1 - v)), or q v at the end, so S(u, v) = S(1 - u, v) and both parts have the same v
    // everywhere: the larger u is seen (8.7.4.5.7). The triangles of both parts are not symmetric, their errors of v must not decide. The errors have
    // the opposite signs in both cases.
    QFETCH(bool, isGrowing);
    constexpr std::array<double, 4> SQUARE = { 0.0, 0.0, 1.0 / 3.0, 1.0 };
    constexpr std::array<double, 4> Q = { 0.0, 4.0 / 3.0, 4.0 / 3.0, 0.0 };
    RasterTestMeshData mesh(-32.0, 1.0 / 128.0);
    addPatch(mesh, getTensorPoints([&](int column, int row)
    {
        const double q = Q[size_t(column)];
        return QPointF(30.0 + 140.0 * q, 30.0 + 55.0 * (row / 3.0 + SQUARE[size_t(row)]) + 30.0 * q * (isGrowing ? row / 3.0 : 1.0 - row / 3.0));
    }), { { 0, 0, 0 }, { 0, 1, 0 }, { 1, 1, 0 }, { 1, 0, 0 } });
    const Image image(writeMesh("/ShadingType 7 /ColorSpace /DeviceRGB", mesh, 3));
    QVERIFY(image.errors.isEmpty());
    int count = 0;
    for (int y = 0; y < SIZE; ++y)
    {
        for (int x = 0; x < SIZE; ++x)
        {
            // 55 v^2 + (55 - 30 q) v + 30 + 30 q - y = 0, or 55 v^2 + (55 + 30 q) v + 30 - y = 0
            const double q = (x + 0.5 - 30.0) / 140.0;
            const double linear = isGrowing ? 55.0 + 30.0 * q : 55.0 - 30.0 * q;
            const double constant = isGrowing ? 30.0 : 30.0 + 30.0 * q;
            const double v = (-linear + std::sqrt(std::max(linear * linear - 220.0 * (constant - y - 0.5), 0.0))) / 110.0;
            if (q > 0.02 && q < 0.98 && v > 0.02 && v < 0.98)
            {
                ++count;
                QVERIFY2(std::abs(image.getValue(x, y, 0) - 0.5 * (1.0 + std::sqrt(1.0 - q))) < 0.01 && std::abs(image.getValue(x, y, 1) - v) < 0.01,
                         qPrintable(QString("(%1, %2): %3 %4, expected %5 %6").arg(x).arg(y).arg(image.getValue(x, y, 0)).arg(image.getValue(x, y, 1)).arg(0.5 * (1.0 + std::sqrt(1.0 - q))).arg(v)));
            }
        }
    }
    QVERIFY(count > 8000);
}

void RasterShadingTest::innerPoints_data()
{
    // Displacements of the four inner control points of a square with straight sides
    QTest::addColumn<QPointF>("displacement");
    QTest::addColumn<std::array<double, 4>>("signs");
    using Signs = std::array<double, 4>;
    QTest::newRow("along u") << QPointF(45, 0) << Signs{ 1, 1, 1, 1 };
    QTest::newRow("along v") << QPointF(0, 45) << Signs{ 1, 1, 1, 1 };
    QTest::newRow("along both") << QPointF(-30, 30) << Signs{ 1, 1, 1, 1 };
    QTest::newRow("twisted") << QPointF(25, 20) << Signs{ 1, -1, -1, 1 };
    for (int i = 0; i < 4; ++i)
    {
        Signs signs = { };
        signs[size_t(i)] = 1.0;
        QTest::addRow("only the point %d", i) << QPointF(60, -60) << signs;
        QTest::addRow("only the point %d, along u", i) << QPointF(80, 0) << signs;
        QTest::addRow("only the point %d, along v", i) << QPointF(0, 80) << signs;
    }
}

void RasterShadingTest::innerPoints()
{
    // The outer curves are lines and need no division, only the inner points say how fine the grid has to be. The square is from 20 to 180:
    // S(u, v) = 20 + 160 (u, v) + d B(u, v), where B is the sum of the inner Bernstein polynomials with the signs of the points.
    // The triangles are at most 3/32 of a pixel from the surface.
    constexpr double MAXIMUM_ERROR = 3.0 / 32.0;
    QFETCH(QPointF, displacement);
    using Signs = std::array<double, 4>;
    QFETCH(Signs, signs);
    RasterTestMeshData mesh;
    addPatch(mesh, getTensorPoints([&](int column, int row)
    {
        const bool isInner = column % 3 != 0 && row % 3 != 0;
        return QPointF(20.0 + 160.0 * column / 3.0, 20.0 + 160.0 * row / 3.0) + (isInner ? signs[size_t(2 * (column - 1) + row - 1)] : 0.0) * displacement;
    }), getCornerColors());
    const auto getPoint = [&](double u, double v)
    {
        const std::array<double, 2> weightsU = { 3.0 * u * (1.0 - u) * (1.0 - u), 3.0 * u * u * (1.0 - u) };
        const std::array<double, 2> weightsV = { 3.0 * v * (1.0 - v) * (1.0 - v), 3.0 * v * v * (1.0 - v) };
        const double sum = signs[0] * weightsU[0] * weightsV[0] + signs[1] * weightsU[0] * weightsV[1] + signs[2] * weightsU[1] * weightsV[0] + signs[3] * weightsU[1] * weightsV[1];
        return QPointF(20.0 + 160.0 * u, 20.0 + 160.0 * v) + sum * displacement;
    };
    const QString failure = compare(Image(writeMesh("/ShadingType 7 /ColorSpace /DeviceRGB", mesh, 3)), [&](double x, double y) -> std::optional<Color>
    {
        if (x < 20.0 || x > 180.0 || y < 20.0 || y > 180.0)
        {
            return std::nullopt;
        }

        // The map is one to one here, a simple iteration goes to the only solution
        double u = (x - 20.0) / 160.0;
        double v = (y - 20.0) / 160.0;
        for (int i = 0; i < 60; ++i)
        {
            const QPointF error = QPointF(x, y) - getPoint(u, v);
            u += 0.7 * error.x() / 160.0;
            v += 0.7 * error.y() / 160.0;
        }
        return getPatchColor(getCornerColors(), u, v);
    }, MAXIMUM_ERROR / 160.0);
    QVERIFY2(failure.isEmpty(), qPrintable(failure));
}

void RasterShadingTest::chordsOfCurves_data()
{
    // The height of the arc, the line of its ends in pixels and the limit of the cells (0 = the usual one)
    QTest::addColumn<double>("height");
    QTest::addColumn<double>("line");
    QTest::addColumn<int>("cellCount");
    QTest::newRow("under the tolerance") << 0.03 << 127.99 << 0;
    for (int cellCount = 100; cellCount < 100000; cellCount *= 2)
    {
        QTest::addRow("divided less, %d cells", cellCount) << 2.0 << 127.9 << cellCount;
    }
}

void RasterShadingTest::chordsOfCurves()
{
    // A side of the patch is an arc into the patch replaced by its chord, which is thus out of the control points of the inner parts of the patch. The chord is in
    // another tile than the arc and it has to be drawn there. The inner points are far on both sides, so the patch needs many cells.
    QFETCH(double, height);
    QFETCH(double, line);
    QFETCH(int, cellCount);
    const double top = 200.0 - line;
    std::vector<QPointF> points = getStraightPoints({ QPointF(10, 10), QPointF(10, top), QPointF(190, top), QPointF(190, 10) });
    points[4] -= QPointF(0, height / 0.75);
    points[5] -= QPointF(0, height / 0.75);
    points.insert(points.end(), { QPointF(1500, 30), QPointF(1500, 50), QPointF(-1500, 50), QPointF(-1500, 30) });
    Bits bits;
    bits.add(0, 8);
    for (const QPointF& point : points)
    {
        bits.add(quint64(std::llround((point.x() + 2048.0) / 4096.0 * 4294967295.0)), 32).add(quint64(std::llround((point.y() + 2048.0) / 4096.0 * 4294967295.0)), 32);
    }
    bits.add(0x40, 8).add(0xFF, 8).add(0x80, 8).add(0x00, 8);
    const Page::Write write = [&bits](RasterTestPage& page)
    {
        page.add(page.addResource("Shading", page.addStream("/ShadingType 7 /ColorSpace /DeviceGray /BitsPerCoordinate 32 /BitsPerComponent 8 /BitsPerFlag 8 /Decode [-2048 2048 -2048 2048 0 1]", bits.getData())) + " sh");
    };
    pdf::PDFRasterShadingLimits limits;
    if (cellCount > 0)
    {
        limits.cellCount = cellCount;
        limits.pixelsOfCell = 1000000;
    }
    const QSize size(200, 200);
    const std::vector<float> expected = Page(write, size, 256, limits).draw();
    for (const int tileSize : { 64, 128 })
    {
        QVERIFY(Page(write, size, tileSize, limits).draw() == expected);
    }

    // The row over the boundary of the tiles is touched
    QVERIFY(std::any_of(expected.cbegin() + 127 * 200 * 4, expected.cbegin() + 128 * 200 * 4, [](float value) { return value > 0.0f; }));
}

void RasterShadingTest::dividedLess()
{
    // Over the limit of the cells, the patches are divided only a little less, so the picture is nearly the same
    RasterTestMeshData mesh(-64.0, 1.0 / 192.0);
    std::vector<QPointF> points = getStraightPoints({ QPointF(20, 20), QPointF(20, 120), QPointF(180, 170), QPointF(180, 40) });
    points[4] += QPointF(0, 80);
    points[5] -= QPointF(0, 80);
    points[10] -= QPointF(0, 50);
    points[11] += QPointF(0, 50);
    addPatch(mesh, points, getCornerColors());
    const Page::Write write = writeMesh("/ShadingType 6 /ColorSpace /DeviceRGB", mesh, 3);
    const Image complete(write);
    QVERIFY(complete.errors.isEmpty());
    pdf::PDFRasterShadingLimits limits;
    limits.pixelsOfCell = 1000000;
    limits.cellCount = 100000;
    while (Image(write, limits).errors.isEmpty())
    {
        limits.cellCount = limits.cellCount * 9 / 10;
        QVERIFY(limits.cellCount > 100);
    }

    // One step has an error four times larger
    const Image image(write, limits);
    double difference = 0.0;
    for (int y = 0; y < SIZE; ++y)
    {
        for (int x = 0; x < SIZE; ++x)
        {
            if (complete.getAlpha(x, y) == 1.0 && image.getAlpha(x, y) == 1.0)
            {
                for (int i = 0; i < 3; ++i)
                {
                    difference = std::max(difference, std::abs(complete.getValue(x, y, i) - image.getValue(x, y, i)));
                }
            }
        }
    }
    QVERIFY2(difference > 0.0 && difference < 0.004, qPrintable(QString::number(difference)));
}

void RasterShadingTest::cornerColors_data()
{
    QTest::addColumn<bool>("isPatch");
    QTest::newRow("triangle") << false;
    QTest::newRow("patch") << true;
}

void RasterShadingTest::cornerColors()
{
    // All the corners but one have the same color: the item does not have one color
    QFETCH(bool, isPatch);
    const std::array<QPointF, 4> corners = { QPointF(20, 30), QPointF(20, 170), QPointF(180, 170), QPointF(180, 30) };
    for (size_t i = 0; i < (isPatch ? 4 : 3); ++i)
    {
        std::vector<Color> colors(4, Color{ 0.2, 0.2, 0.2 });
        RasterTestMeshData mesh;

        // Another item before it has only this color
        if (isPatch)
        {
            addPatch(mesh, getStraightPoints({ QPointF(2, 2), QPointF(2, 8), QPointF(8, 8), QPointF(8, 2) }), colors);
        }
        else
        {
            for (const QPointF& point : { QPointF(2, 2), QPointF(2, 8), QPointF(8, 8) })
            {
                mesh.addFlag(0).addPoint(point).addColor(colors[0]);
            }
        }
        colors[i] = { 0.8, 0.2, 0.2 };
        if (isPatch)
        {
            addPatch(mesh, getStraightPoints(corners), colors);
        }
        else
        {
            for (size_t j = 0; j < 3; ++j)
            {
                mesh.addFlag(0).addPoint(corners[j]).addColor(colors[j]);
            }
        }
        const Image image(writeMesh(QByteArray(isPatch ? "/ShadingType 6" : "/ShadingType 4") + " /ColorSpace /DeviceRGB", mesh, 3));

        // The pixel (60, 130) is in the triangle too
        double weight = 0.0;
        if (isPatch)
        {
            const double u = 40.5 / 160.0;
            const double v = 100.5 / 140.0;
            weight = std::array{ (1.0 - u) * (1.0 - v), (1.0 - u) * v, u * v, u * (1.0 - v) }[i];
        }
        else
        {
            weight = getWeights({ corners[0], corners[1], corners[2] }, QPointF(60.5, 130.5)).value()[i];
        }
        QVERIFY(std::abs(image.getValue(60, 130, 0) - (0.2 + 0.6 * weight)) < 1.0e-4);
    }
}

void RasterShadingTest::commonCurve_data()
{
    // The curve is common to two patches, which have it in the same or in the opposite direction and as another side
    QTest::addColumn<int>("side");
    QTest::addColumn<bool>("isReversed");
    for (int side = 0; side < 4; ++side)
    {
        QTest::addRow("side %d", side) << side << false;
        QTest::addRow("side %d, reversed", side) << side << true;
    }
}

void RasterShadingTest::commonCurve()
{
    // Two patches of one color with a common curve and very different other edges, so they are divided into different grids. With an alpha there is no line on the curve.
    QFETCH(int, side);
    QFETCH(bool, isReversed);
    const std::array<QPointF, 4> curve = { QPointF(-20, 80), QPointF(70, 190), QPointF(110, -20), QPointF(220, 115.25) };
    const auto createPatch = [&](size_t firstCorner, bool isCurveReversed, const QPointF& corner, const QPointF& otherCorner, double bend)
    {
        // The corner is beside the beginning of the curve
        std::array<QPointF, 4> points = curve;
        std::array<QPointF, 2> others = { otherCorner, corner };
        if (isCurveReversed)
        {
            std::reverse(points.begin(), points.end());
            std::reverse(others.begin(), others.end());
        }
        std::vector<QPointF> patch = getStraightPoints({ points[0], points[3], others[0], others[1] });
        patch[1] = points[1];
        patch[2] = points[2];
        patch[7] += QPointF(0, bend);
        patch[8] -= QPointF(0, bend);

        // Another side of the patch is the curve then
        std::rotate(patch.begin(), patch.end() - qsizetype(3 * firstCorner), patch.end());
        return patch;
    };

    const Color color = { 0.25, 0.5, 0.75 };
    RasterTestMeshData mesh(-512.0, 1.0 / 64.0);
    addPatch(mesh, createPatch(size_t(side), false, QPointF(-60, 260), QPointF(260, 250), 0.0), { color, color, color, color });
    addPatch(mesh, createPatch(0, isReversed, QPointF(-50, -80), QPointF(270, -60), 90.0), { color, color, color, color });
    const Image image([&](RasterTestPage& page) { page.add(page.addState("/ca 0.5") + " gs " + page.addMeshShading("/ShadingType 6 /ColorSpace /DeviceRGB", mesh, 3) + " sh"); });
    QVERIFY2(image.errors.isEmpty(), qPrintable(image.errors.join("; ")));
    for (int x = 0; x < SIZE; ++x)
    {
        for (int y = 0; y < SIZE; ++y)
        {
            QVERIFY2(image.getAlpha(x, y) == 0.5 && std::abs(image.getValue(x, y, 1) - 0.5) < 1.0e-5, qPrintable(QString("(%1, %2): %3").arg(x).arg(y).arg(image.getAlpha(x, y))));
        }
    }
}

void RasterShadingTest::overlappingPatches()
{
    // The later patch covers the earlier one, whatever their parameters are
    RasterTestMeshData mesh;
    const std::vector<Color> red(4, Color{ 1, 0, 0 });
    const std::vector<Color> green(4, Color{ 0, 1, 0 });
    addPatch(mesh, getStraightPoints({ QPointF(20, 20), QPointF(20, 120), QPointF(120, 120), QPointF(120, 20) }), red);
    addPatch(mesh, getStraightPoints({ QPointF(70, 70), QPointF(70, 170), QPointF(170, 170), QPointF(170, 70) }), green);
    const Image image(writeMesh("/ShadingType 6 /ColorSpace /DeviceRGB", mesh, 3));
    const QString failure = compare(image, [](double x, double y) -> std::optional<Color>
    {
        if (x >= 70 && x <= 170 && y >= 70 && y <= 170)
        {
            return Color{ 0, 1, 0 };
        }
        return x >= 20 && x <= 120 && y >= 20 && y <= 120 ? std::optional(Color{ 1, 0, 0 }) : std::nullopt;
    }, 1.0e-6);
    QVERIFY2(failure.isEmpty(), qPrintable(failure));
}

void RasterShadingTest::largePatch()
{
    // A patch of 40,000 units with a curved edge going through the page: x = 100 + 20000 (2 u - 1), the upper edge y = 100 + 1000 (2 u - 1) + c (2 u - 1)^3, c = 8 000 000: within
    // the page |2 u - 1| < 0.005, so the edge is y = 100 + 0.05 (x - 100) + (x - 100)^3 / 10^6. The colors are bilinear.
    const auto getUpper = [](double x) { return 100.0 + 0.05 * (x - 100.0) + std::pow(x - 100.0, 3.0) / 1.0e6; };

    // The cubic a + b w + c w^3 of w = 2 u - 1 by its Bezier values: its value and derivatives at the ends
    const double a = 100.0;
    const double b = 1000.0;
    const double c = 8.0e6;
    const double slope = 2.0 * (b + 3.0 * c) / 3.0;
    const std::array<double, 4> upper = { a - b - c, a - b - c + slope, a + b + c - slope, a + b + c };
    std::vector<QPointF> points;
    const double bottom = -2.0e7;
    const auto getX = [](int i) { return 100.0 + 20000.0 * (2.0 * i / 3.0 - 1.0); };
    for (int i = 0; i < 3; ++i)
    {
        points.push_back(QPointF(getX(0), bottom + (upper[0] - bottom) * i / 3.0));
    }
    for (int i = 0; i < 3; ++i)
    {
        points.push_back(QPointF(getX(i), upper[size_t(i)]));
    }
    for (int i = 0; i < 3; ++i)
    {
        points.push_back(QPointF(getX(3), upper[3] + (bottom - upper[3]) * i / 3.0));
    }
    for (int i = 3; i > 0; --i)
    {
        points.push_back(QPointF(getX(i), bottom));
    }

    // 32 bits for a coordinate from -2^25 to 2^25
    const double origin = -33554432.0;
    const double size = 67108864.0;
    Bits bits;
    bits.add(0, 8);
    for (const QPointF& point : points)
    {
        bits.add(quint64(std::llround((point.x() - origin) / size * 4294967295.0)), 32).add(quint64(std::llround((point.y() - origin) / size * 4294967295.0)), 32);
    }
    for (const Color& color : std::vector<Color>{ { 0, 0, 0 }, { 0, 1, 0 }, { 1, 1, 0 }, { 1, 0, 0 } })
    {
        for (const double value : color)
        {
            bits.add(value > 0.0 ? 255 : 0, 8);
        }
    }
    QElapsedTimer timer;
    timer.start();
    const Image image([&](RasterTestPage& page)
    {
        page.add(page.addResource("Shading", page.addStream("/ShadingType 6 /ColorSpace /DeviceRGB /BitsPerCoordinate 32 /BitsPerComponent 8 /BitsPerFlag 8 /Decode [" +
                                                            RasterTestPage::numbers({ origin, origin + size, origin, origin + size, 0, 1, 0, 1, 0, 1 }) + "]", bits.getData())) + " sh");
    });
    const QString failure = compare(image, [&](double x, double y) -> std::optional<Color>
    {
        return y <= getUpper(x) ? std::optional(Color{ 0.5 + (x - 100.0) / 40000.0, (y - bottom) / (getUpper(x) - bottom), 0.0 }) : std::nullopt;
    }, 1.0e-3, 0.12);
    QVERIFY2(failure.isEmpty(), qPrintable(failure));
}

void RasterShadingTest::meshData_data()
{
    // Numbers of the bits of the flag, of a coordinate and of a component
    QTest::addColumn<int>("type");
    QTest::addColumn<int>("flagBits");
    QTest::addColumn<int>("coordinateBits");
    QTest::addColumn<int>("componentBits");
    for (const int type : { 4, 5, 6, 7 })
    {
        for (const auto& [flagBits, coordinateBits, componentBits] : { std::tuple(2, 4, 4), std::tuple(4, 12, 2), std::tuple(8, 24, 12), std::tuple(2, 32, 1), std::tuple(8, 8, 16) })
        {
            QTest::addRow("type %d, %d, %d, %d", type, flagBits, coordinateBits, componentBits) << type << flagBits << coordinateBits << componentBits;
        }
    }
}

void RasterShadingTest::meshData()
{
    // All sizes of the numbers; each vertex of the types 4 and 5 begins with a new byte. The square from 0 to the largest coordinate 160; the colors
    // of the corners are 0 or 1 and they have three components.
    QFETCH(int, type);
    QFETCH(int, flagBits);
    QFETCH(int, coordinateBits);
    QFETCH(int, componentBits);

    // 15 is divided by 3 without a rest, so also the points of 4 bits are exact
    const auto addPoint = [&](Bits& bits, double x, double y)
    {
        const double maximum = std::pow(2.0, coordinateBits) - 1.0;
        bits.add(quint64(std::llround(x * maximum)), coordinateBits).add(quint64(std::llround(y * maximum)), coordinateBits);
    };
    const auto addColor = [&](Bits& bits, const Color& color)
    {
        for (const double value : color)
        {
            bits.add(value > 0.0 ? (quint64(1) << componentBits) - 1 : 0, componentBits);
        }
    };
    const std::vector<Color>& colors = getCornerColors();
    const std::array<QPointF, 4> corners = { QPointF(0, 0), QPointF(0, 1), QPointF(1, 1), QPointF(1, 0) };
    Bits bits;
    if (type <= 5)
    {
        // Two triangles with the common edge from (0, 1) to (1, 0): the type 4 by the flag 1
        for (const size_t corner : { size_t(0), size_t(1), size_t(3), size_t(2) })
        {
            if (type == 4)
            {
                // The upper bits of the flag are ignored
                bits.add(corner == 2 ? (flagBits > 2 ? 5 : 1) : 0, flagBits);
            }
            addPoint(bits, corners[corner].x(), corners[corner].y());
            addColor(bits, colors[corner]);
            bits.align();
        }
    }
    else
    {
        bits.add(0, flagBits);
        const std::vector<QPointF> points = type == 6 ? getStraightPoints(corners) : getTensorPoints([](int column, int row) { return QPointF(column / 3.0, row / 3.0); });
        for (const QPointF& point : points)
        {
            addPoint(bits, point.x(), point.y());
        }
        for (const Color& color : colors)
        {
            addColor(bits, color);
        }
    }
    QByteArray entries = "/ShadingType " + QByteArray::number(type) + " /ColorSpace /DeviceRGB /BitsPerCoordinate " + QByteArray::number(coordinateBits) + " /BitsPerComponent " + QByteArray::number(componentBits) + " /Decode [20 180 20 180 0 1 0 1 0 1]";
    entries += type == 5 ? QByteArray(" /VerticesPerRow 2") : " /BitsPerFlag " + QByteArray::number(flagBits);
    const Image image([&](RasterTestPage& page) { page.add(page.addResource("Shading", page.addStream(entries, bits.getData())) + " sh"); });
    const QString failure = compare(image, [&](double x, double y) -> std::optional<Color>
    {
        const double u = (x - 20.0) / 160.0;
        const double v = (y - 20.0) / 160.0;
        if (u < 0.0 || u > 1.0 || v < 0.0 || v > 1.0)
        {
            return std::nullopt;
        }
        if (type >= 6)
        {
            return getPatchColor(colors, u, v);
        }
        return u + v <= 1.0 ? mix({ colors[0], colors[1], colors[3] }, { 1.0 - u - v, v, u }) : mix({ colors[2], colors[1], colors[3] }, { u + v - 1.0, 1.0 - u, 1.0 - v });
    }, coordinateBits < 16 ? 0.006 : 1.0e-4);
    QVERIFY2(failure.isEmpty(), qPrintable(failure));
}

// ---------------------------------------------------------------------------------------------------------------------
//  The renderer
// ---------------------------------------------------------------------------------------------------------------------

void RasterShadingTest::addMeshRows()
{
    QTest::newRow("triangles") << Page::Write([](RasterTestPage& page)
    {
        std::mt19937 random(5);
        RasterTestMeshData mesh(-32.0, 1.0 / 128.0);
        for (int i = 0; i < 300; ++i)
        {
            const double size = i % 10 == 0 ? 150.0 : 12.0;
            const QPointF position(random() % 200, random() % 200);
            for (int j = 0; j < 3; ++j)
            {
                mesh.addFlag(0).addPoint(position + QPointF(size * (random() % 1000) / 1000.0, size * (random() % 1000) / 1000.0)).addColor({ (random() % 100) / 99.0, (random() % 100) / 99.0, (random() % 100) / 99.0 });
            }
        }
        page.add(page.addMeshShading("/ShadingType 4 /ColorSpace /DeviceRGB", mesh, 3) + " sh");
    });
    QTest::newRow("patches") << Page::Write([](RasterTestPage& page)
    {
        // Random points, so most patches are folded
        std::mt19937 random(7);
        RasterTestMeshData mesh(-32.0, 1.0 / 128.0);
        for (int i = 0; i < 12; ++i)
        {
            const double size = i % 4 == 0 ? 180.0 : 60.0;
            const QPointF position(random() % 150, random() % 150);
            std::vector<QPointF> points;
            for (int j = 0; j < 16; ++j)
            {
                points.push_back(position + QPointF(size * (random() % 1000) / 1000.0, size * (random() % 1000) / 1000.0));
            }
            addPatch(mesh, points, getCornerColors());
        }
        page.add(page.addMeshShading("/ShadingType 7 /ColorSpace /DeviceRGB", mesh, 3) + " sh");
    });
}

void RasterShadingTest::sameBits_data()
{
    QTest::addColumn<Page::Write>("write");
    QTest::newRow("types 1 to 3") << Page::Write([](RasterTestPage& page)
    {
        page.add(page.addShading("/ShadingType 2 /ColorSpace /DeviceRGB /Coords [13 17 171 93] /BBox [5.3 6.7 180 190]" + getGradientFunction()) + " sh ");
        page.add(page.addShading("/ShadingType 3 /ColorSpace /DeviceRGB /Coords [60 140 10 140 130 35.7] /Extend [true false]" + getGradientFunction()) + " sh ");
        page.add("/Pattern cs " + page.addShadingPattern("/ShadingType 1 /ColorSpace /DeviceRGB /Background [0.1 0.2 0.3] /Matrix [50 20 -30 40 120 30] /Function " +
                                                         page.addStream("/FunctionType 4 /Domain [0 1 0 1] /Range [0 1 0 1 0 1]", "{ 2 copy mul sqrt }")) + " scn 90 10 90.4 70.3 re f");
    });
    QTest::newRow("interpolated colors") << Page::Write([](RasterTestPage& page)
    {
        // A smooth shading, one with a jump, and one with a steep start
        const QByteArray space = page.createDeviceN({ "Orange", "Violet" }, { { 0, 0.5, 1, 0 }, { 0.5, 1, 0, 0 } });
        page.add(page.addShading("/ShadingType 2 /ColorSpace " + space + " /Coords [3 7 151 183] /Function " + RasterTestPage::createExponentialFunction({ 0.1, 1.0 }, { 0.9, 0.2 }, 3.0)) + " sh ");
        page.add(page.addShading("/ShadingType 3 /ColorSpace " + space + " /Coords [60 140 10 140 130 45.7] /Function " + page.addStream("/FunctionType 4 /Domain [0 1] /Range [0 1 0 1]", "{ dup 0.4 gt { dup 0.3 mul exch } { dup } ifelse }")) + " sh ");
        page.add(page.addShading("/ShadingType 2 /ColorSpace /DeviceRGB /BBox [100 10 190 90] /Coords [100 10 190 70] /Function " + RasterTestPage::createExponentialFunction({ 1.0, 0.2, 0.0 }, { 0.0, 0.8, 1.0 }, 0.3)) + " sh ");
    });
    addMeshRows();
}

void RasterShadingTest::sameBits()
{
    QFETCH(Page::Write, write);
    const QSize size(401, 397);
    const Page page(write, size, 128);
    QVERIFY(page.errors.empty());
    const std::vector<float> expected = page.draw();
    QVERIFY(std::any_of(expected.cbegin(), expected.cend(), [](float value) { return value > 0.0f && value < 1.0f; }));
    for (const int tileSize : { 64, 256 })
    {
        QVERIFY(Page(write, size, tileSize).draw() == expected);
    }

    // More threads draw the tiles at once, and nothing is computed before
    {
        const Page common(write, size, 64);
        std::vector<std::vector<float>> values(6);
        std::vector<std::thread> threads;
        for (std::vector<float>& threadValues : values)
        {
            threads.emplace_back([&common, &threadValues]() { threadValues = common.draw(); });
        }
        for (std::thread& thread : threads)
        {
            thread.join();
        }
        for (const std::vector<float>& threadValues : values)
        {
            QVERIFY(threadValues == expected);
        }
    }

    // The last tiles are drawn first
    {
        const Page reversed(write, size, 64);
        reversed.draw(QRect(300, 300, 101, 97));
        reversed.draw(QRect(100, 100, 300, 200));
        QVERIFY(reversed.draw() == expected);
    }

    // Many more rows of tiles than columns
    const QSize tallSize(120, 900);
    QVERIFY(Page(write, tallSize, 64).draw() == Page(write, tallSize, 256).draw());

    // Also those of the patches divided less than they need
    pdf::PDFRasterShadingLimits limits;
    limits.cellCount = 300;
    limits.pixelsOfCell = 1000000;
    const std::vector<float> limited = Page(write, size, 128, limits).draw();
    for (const int tileSize : { 64, 256 })
    {
        QVERIFY(Page(write, size, tileSize, limits).draw() == limited);
    }

    // A part has the same bits in its tiles
    for (const QRect& part : { QRect(130, 140, 10, 10), QRect(390, 380, 11, 17), QRect(0, 0, 1, 1) })
    {
        const std::vector<float> values = page.draw(part);
        for (int y = part.top(); y <= part.bottom(); ++y)
        {
            const size_t offset = (size_t(y) * size_t(size.width()) + size_t(part.left())) * 4;
            QVERIFY(std::equal(values.cbegin() + qsizetype(offset), values.cbegin() + qsizetype(offset + size_t(part.width()) * 4), expected.cbegin() + qsizetype(offset)));
        }
    }

    // The same shading with a region that is not a whole tile: the clip begins inside of the tiles. It is another page with smaller objects, so other colors can
    // be interpolated; the exact ones have the same bits.
    const Page::Write writeClipped = [&write](RasterTestPage& p) { p.add("51.2 33.1 80 90 re W n "); write(p); };
    const std::vector<float> clippedValues = Page(writeClipped, size, 64).draw();
    const std::vector<float> exactClippedValues = Page(writeClipped, size, 64, getExactLimits()).draw();
    const std::vector<float> exactValues = Page(write, size, 128, getExactLimits()).draw();
    for (int y = 200; y < 300; ++y)
    {
        const size_t offset = (size_t(y) * size_t(size.width()) + 120) * 4;
        const auto getRow = [offset](const std::vector<float>& values) { return std::vector<float>(values.cbegin() + qsizetype(offset), values.cbegin() + qsizetype(offset + 400)); };
        QVERIFY(getRow(exactClippedValues) == getRow(exactValues));
        QVERIFY(getDifference(getRow(clippedValues), getRow(exactValues)) <= INTERPOLATION_ERROR);
    }
}

void RasterShadingTest::movedSource_data()
{
    sameBits_data();
}

void RasterShadingTest::movedSource()
{
    // A source moved by a vector gives the same as the shading that is moved in the page: the cells of a tiling pattern
    QFETCH(Page::Write, write);
    for (const QPointF& offset : { QPointF(3, -5), QPointF(1, 0), QPointF(0, 1), QPointF(10.25, 7.5), QPointF(-20.75, 0.125), QPointF(62.5, 0), QPointF(0, 62.75), QPointF(-70, 3.5), QPointF(2.25, -70) })
    {
        const Page page([&write](RasterTestPage& p) { p.add("q "); write(p); });
        const Page moved([&](RasterTestPage& p) { p.add("q " + RasterTestPage::concat(QTransform::fromTranslate(offset.x(), -offset.y()))); write(p); });
        QVERIFY(page.drawList->getSource(0).isMovable());

        constexpr int COUNT = SOURCE_ROWS;
        const RasterTestRow values = getSourceRows(page, 0, offset, QPoint(64, 64));
        const RasterTestRow expected = getSourceRows(moved, 0, QPointF(), QPoint(64, 64));
        const RasterTestRow original = getSourceRows(page, 0, QPointF(), QPoint(64, 64));
        int differenceCount = 0;
        bool isMoved = false;
        for (size_t i = 0; i < values.size(); ++i)
        {
            const bool isPainted = values[i % (COUNT * COUNT)] > 0.0f && expected[i % (COUNT * COUNT)] > 0.0f;
            const bool isSame = std::abs(values[i] - expected[i]) < 1.0e-4f;
            differenceCount += isSame || (i >= COUNT * COUNT && !isPainted) ? 0 : 1;
            isMoved = isMoved || std::abs(values[i] - original[i]) > 1.0e-3f;
        }

        // The center of a pixel on an edge can be on its other side by the rounding
        QVERIFY2(differenceCount < 30, qPrintable(QString::number(differenceCount)));
        QVERIFY(isMoved);
    }
}

void RasterShadingTest::movedEdge()
{
    // A move by exactly one pixel moves the clip of the source too
    const Page page([](RasterTestPage& p) { p.add(p.addShading("/ShadingType 2 /ColorSpace /DeviceRGB /Coords [0 0 200 30] /Extend [true true] /BBox [80 90 110 120]" + getGradientFunction()) + " sh"); });
    const RasterTestRow original = getSourceRows(page, 0, QPointF(), QPoint(64, 64));
    for (const QPoint& offset : { QPoint(1, 0), QPoint(-1, 0), QPoint(0, 1), QPoint(0, -1) })
    {
        const RasterTestRow moved = getSourceRows(page, 0, offset, QPoint(64, 64));
        for (int y = 1; y < SOURCE_ROWS - 1; ++y)
        {
            for (int x = 1; x < SOURCE_ROWS - 1; ++x)
            {
                QCOMPARE(moved[size_t(y * SOURCE_ROWS + x)], original[size_t((y - offset.y()) * SOURCE_ROWS + x - offset.x())]);
            }
        }
    }
}

void RasterShadingTest::writtenRows_data()
{
    // Shadings that do not paint every pixel, each way of the computation of their colors
    QTest::addColumn<Page::Write>("write");
    const std::vector<std::pair<const char*, QByteArray>> shadings = { { "axial along the rows", "/ShadingType 2 /Coords [80 0 110 0]" }, { "axial along the columns", "/ShadingType 2 /Coords [0 90 0 120]" }, { "axial", "/ShadingType 2 /Coords [80 90 110 120]" },
                                                                       { "short axial", "/ShadingType 2 /Coords [90 90 95 98]" }, { "radial", "/ShadingType 3 /Coords [100 100 10 105 100 25]" }, { "short radial", "/ShadingType 3 /Coords [100 100 10 101 100 15]" } };
    for (const auto& [name, entries] : shadings)
    {
        for (const bool isBox : { false, true })
        {
            QTest::addRow("%s%s", name, isBox ? ", box" : "") << Page::Write([entries, isBox](RasterTestPage& page)
            {
                page.add(page.addShading(entries + " /ColorSpace /DeviceRGB" + (isBox ? " /Extend [true true] /BBox [80.3 90.3 115 118]" : "") + getGradientFunction()) + " sh");
            });
        }
    }
    QTest::newRow("function-based") << Page::Write([](RasterTestPage& page)
    {
        page.add(page.addShading("/ShadingType 1 /ColorSpace /DeviceRGB /Matrix [20 10 -10 20 95 90] /Function " + page.addStream("/FunctionType 4 /Domain [0 1 0 1] /Range [0 1 0 1 0 1]", "{ 2 copy mul }")) + " sh");
    });
    RasterTestMeshData mesh;
    addPatch(mesh, getStraightPoints({ QPointF(80, 85), QPointF(90, 120), QPointF(120, 110), QPointF(110, 80) }), getCornerColors());
    QTest::newRow("mesh") << writeMesh("/ShadingType 6 /ColorSpace /DeviceRGB", mesh, 3);
}

void RasterShadingTest::writtenRows()
{
    // Every value of the rows is a finite number, also in the pixels that are not painted: the renderer multiplies all of them. The second area is out of most of the shadings.
    QFETCH(Page::Write, write);
    const Page page(write);
    QVERIFY(page.errors.empty());
    for (const QPoint& corner : { QPoint(64, 64), QPoint(0, 0) })
    {
        const RasterTestRow values = getSourceRows(page, 0, QPointF(), corner);
        QVERIFY(std::all_of(values.cbegin(), values.cend(), [](float value) { return std::isfinite(value); }));
        QVERIFY(std::any_of(values.cbegin(), values.cbegin() + SOURCE_ROWS * SOURCE_ROWS, [](float value) { return value == 0.0f; }));
        QVERIFY(corner.isNull() || std::any_of(values.cbegin(), values.cbegin() + SOURCE_ROWS * SOURCE_ROWS, [](float value) { return value > 0.0f; }));
    }
}

void RasterShadingTest::memoryOfSources()
{
    // The memory told by getMemorySize suffices, also for a DeviceN space with many components: getRows takes it from a block of this size
    const Page page([](RasterTestPage& p)
    {
        const QByteArray space = p.createDeviceN({ "A", "B", "C", "D", "E" }, { { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 }, { 0, 0, 0, 1 }, { 0.5, 0.5, 0, 0 } });
        // A function that cannot be interpolated, so the memory of the exact colors is used together with that of the interpolation
        p.add(p.addShading("/ShadingType 2 /ColorSpace " + space + " /BBox [1.5 1.5 199 199] /Coords [13 17 171 93] /Extend [true true] /Function " +
                           p.addStream("/FunctionType 4 /Domain [0 1] /Range [0 1 0 1 0 1 0 1 0 1]", "{ 1234567 mul sin 2 div 0.5 add dup dup 0.5 mul dup dup }")) + " sh ");
        RasterTestMeshData mesh;
        addPatch(mesh, getStraightPoints({ QPointF(0, 0), QPointF(10, 200), QPointF(200, 180), QPointF(190, 0) }), { { 0, 0.1, 0.2, 0.3, 0.4 }, { 1, 0, 1, 0, 1 }, { 0, 0, 0, 0, 0 }, { 1, 1, 0, 0, 0 } });
        p.add(p.addMeshShading("/ShadingType 6 /ColorSpace " + space, mesh, 5) + " sh ");
        p.add(p.addShading("/ShadingType 1 /ColorSpace /DeviceRGB /Matrix [200 0 0 200 0 0] /Function " + p.addStream("/FunctionType 4 /Domain [0 1 0 1] /Range [0 1 0 1 0 1]", "{ 2 copy mul }")) + " sh");
    }, QSize(256, 256), 256);
    QVERIFY(page.errors.empty());
    for (int i = 0; i < 3; ++i)
    {
        // The renderer has only the memory of the largest source; the planes of the source are zeroed behind their end, if they were too long
        const pdf::PDFRasterSource& source = page.drawList->getSource(i);
        QVERIFY(source.getMemorySize(256) > 0 && source.getMemorySize(64) < source.getMemorySize(256));
        QVERIFY(source.getMemorySize(256) <= page.drawList->getMemorySize());
    }
    const std::vector<float> values = page.draw();
    QVERIFY(std::all_of(values.cbegin(), values.cend(), [](float value) { return value >= 0.0f && value <= 1.0f; }));

    // Every pixel has another color, so nearly the whole size is really used, but nothing behind it. The conversion from RGB to RGB (the last one) uses no memory.
    for (int i = 0; i < 3; ++i)
    {
        const pdf::PDFRasterSource& source = page.drawList->getSource(i);
        pdf::PDFRasterFloatSink sink(*page.drawList);
        pdf::PDFTileRenderer renderer(*page.drawList, sink);
        pdf::PDFGraphicsKernelMemory& memory = renderer.getMemory();
        constexpr size_t COUNT = 256;
        RasterTestRow planes((3 + 1) * COUNT * COUNT);
        std::array<float*, pdf::PDFRasterComponents::MAXIMUM> colors = { planes.data(), planes.data() + COUNT * COUNT, planes.data() + 2 * COUNT * COUNT };
        pdf::PDFRasterSource::Rows rows;
        rows.shape = source.hasShape() ? planes.data() + 3 * COUNT * COUNT : nullptr;
        rows.colors = colors.data();
        rows.area = QRect(0, 0, int(COUNT), int(COUNT));
        rows.rowLength = COUNT;

        constexpr float UNUSED = -12345.0f;
        const pdf::PDFGraphicsKernelMemory::Mark mark = memory.getMark();
        const size_t floatCount = size_t(memory.getSize() - mark) / sizeof(float);
        float* content = memory.takeFloats(floatCount);
        std::fill_n(content, floatCount, UNUSED);
        memory.release(mark);
        source.getRows(rows, renderer);
        QCOMPARE(memory.getMark(), mark);
        size_t usedCount = floatCount;
        while (usedCount > 0 && content[usedCount - 1] == UNUSED)
        {
            --usedCount;
        }
        const qint64 usedSize = qint64(usedCount * sizeof(float));
        const qint64 size = source.getMemorySize(int(COUNT));
        QVERIFY2(usedSize <= size && usedSize > size * (i == 2 ? 90 : 98) / 100, qPrintable(QString("%1: %2 of %3").arg(i).arg(usedSize).arg(size)));
    }
}

void RasterShadingTest::boundsAndWork()
{
    // The bounds are the touched pixels: the object is cut by them. y of the pixels goes down.
    const auto getBounds = [](const Page::Write& write) { return Page(write).drawList->getSource(0).getBounds(); };
    const auto addAxial = [](const QByteArray& entries) { return Page::Write([entries](RasterTestPage& page) { page.add(page.addShading("/ShadingType 2 /ColorSpace /DeviceRGB " + entries + getGradientFunction()) + " sh"); }); };
    QCOMPARE(getBounds(addAxial("/Coords [0 0 200 0] /Extend [true true]")), QRect(0, 0, 200, 200));
    QCOMPARE(getBounds(addAxial("/Coords [20.5 0 100.25 0]")), QRect(20, 0, 81, 200));
    QCOMPARE(getBounds(addAxial("/Coords [0 0 200 0] /BBox [10.5 20.5 30 50]")), QRect(10, 150, 20, 30));
    RasterTestMeshData mesh;
    addPatch(mesh, getStraightPoints({ QPointF(20, 30), QPointF(20, 70), QPointF(60, 70), QPointF(60, 30) }), getCornerColors());
    const QRect meshBounds = getBounds(writeMesh("/ShadingType 6 /ColorSpace /DeviceRGB", mesh, 3));
    QVERIFY(meshBounds.contains(QRect(20, 130, 40, 40)) && QRect(18, 128, 44, 44).contains(meshBounds));

    // The background is everywhere
    QCOMPARE(getBounds([&mesh](RasterTestPage& page) { page.add("/Pattern cs " + page.addPatternOfShading(page.addMeshShading("/ShadingType 6 /ColorSpace /DeviceRGB /Background [0 0 0]", mesh, 3)) + " scn 0 0 200 200 re f"); }), QRect(0, 0, 200, 200));

    // A gradient has no work over that of any other object. The work of a mesh is that of its triangles beside each other in the drawn tiles.
    QCOMPARE(Page(addAxial("/Coords [0 0 200 0]")).drawList->getSource(0).getWork(QRect(0, 0, 200, 200)), qint64(0));
    const auto getTriangleWork = [](int count, const QRect& rect)
    {
        // 5 of 10 in the left upper tile, 4 in the right upper one and 1 in the left lower one. They are small, so nearly all of the time is that of the triangles.
        RasterTestMeshData triangles;
        for (int i = 0; i < count; ++i)
        {
            const int kind = i % 10;
            const QPointF origin = kind < 5 ? QPointF(10, 150) : kind < 9 ? QPointF(150, 150) : QPointF(10, 20);
            triangles.addFlag(0).addPoint(origin).addColor({ 0, 0, 0 }).addFlag(0).addPoint(origin + QPointF(5, 0)).addColor({ 0, 0, 0 }).addFlag(0).addPoint(origin + QPointF(0, 5)).addColor({ 0, 0, 0 });
        }
        const Page trianglePage(writeMesh("/ShadingType 4 /ColorSpace /DeviceRGB", triangles, 3));
        return trianglePage.drawList->getSource(0).getWork(rect);
    };
    const QRect whole(0, 0, 200, 200);
    const qint64 work = getTriangleWork(20000, whole);
    QVERIFY2(work > 20000 * 500 && work < 20000 * 20000, qPrintable(QString::number(work)));
    const auto isNear = [work](qint64 value, double ratio) { return std::abs(double(value) / double(work) - ratio) < 0.08; };
    QVERIFY(isNear(getTriangleWork(10000, whole), 0.5));
    QVERIFY(isNear(getTriangleWork(20000, QRect(0, 0, 100, 100)), 0.5));
    QVERIFY(isNear(getTriangleWork(20000, QRect(130, 0, 70, 100)), 0.4));
    QVERIFY(isNear(getTriangleWork(20000, QRect(0, 150, 128, 50)), 0.1));
    QCOMPARE(getTriangleWork(20000, QRect(150, 150, 50, 50)), qint64(0));

    // The edges between two triangles of a mesh cost less than the outer ones: half of the triangles of a lattice without the other half have more work than all
    RasterTestMeshData lattice(-128.0, 1.0 / 128.0);
    RasterTestMeshData halves(-128.0, 1.0 / 128.0);
    constexpr int LATTICE_SIZE = 101;
    const auto getLatticePoint = [](int column, int row) { return QPointF(3.0 * column - 50.0, 3.0 * row - 50.0); };
    for (int row = 0; row < LATTICE_SIZE; ++row)
    {
        for (int column = 0; column < LATTICE_SIZE; ++column)
        {
            lattice.addPoint(getLatticePoint(column, row)).addColor({ 0, 0, 0 });
            if (row > 0 && column > 0)
            {
                for (const QPointF& point : { getLatticePoint(column - 1, row - 1), getLatticePoint(column, row - 1), getLatticePoint(column - 1, row) })
                {
                    halves.addFlag(0).addPoint(point).addColor({ 0, 0, 0 });
                }
            }
        }
    }
    const auto getMeshWork = [whole](const Page::Write& write) { return Page(write).drawList->getSource(0).getWork(whole); };
    const qint64 latticeWork = getMeshWork(writeMesh("/ShadingType 5 /VerticesPerRow 101 /ColorSpace /DeviceRGB", lattice, 3, false));
    const qint64 halvesWork = getMeshWork(writeMesh("/ShadingType 4 /ColorSpace /DeviceRGB", halves, 3));
    QVERIFY(latticeWork > 0);
    QVERIFY2(halvesWork > 3 * latticeWork / 2, qPrintable(QString("%1, %2").arg(latticeWork).arg(halvesWork)));

    // The same triangles as in the lattice, but all with one orientation: the common edges go in the opposite directions
    RasterTestMeshData oriented(-128.0, 1.0 / 128.0);
    for (int row = 1; row < LATTICE_SIZE; ++row)
    {
        for (int column = 1; column < LATTICE_SIZE; ++column)
        {
            const QPointF topLeft = getLatticePoint(column - 1, row - 1);
            const QPointF topRight = getLatticePoint(column, row - 1);
            const QPointF bottomLeft = getLatticePoint(column - 1, row);
            const QPointF bottomRight = getLatticePoint(column, row);
            for (const QPointF& point : { topLeft, topRight, bottomLeft, bottomRight, bottomLeft, topRight })
            {
                oriented.addFlag(0).addPoint(point).addColor({ 0, 0, 0 });
            }
        }
    }
    QCOMPARE(getMeshWork(writeMesh("/ShadingType 4 /ColorSpace /DeviceRGB", oriented, 3)), latticeWork);

    // A triangle over the corner of four tiles has the work of one in a tile, a wide one has that of a high one
    const auto getPlacedWork = [&getMeshWork](const std::array<QPointF, 3>& triangle)
    {
        RasterTestMeshData triangles;
        for (int i = 0; i < 20000; ++i)
        {
            for (const QPointF& point : triangle)
            {
                triangles.addFlag(0).addPoint(point).addColor({ 0, 0, 0 });
            }
        }
        return double(getMeshWork(writeMesh("/ShadingType 4 /ColorSpace /DeviceRGB", triangles, 3)));
    };
    const double inTile = getPlacedWork({ QPointF(20, 110), QPointF(40, 110), QPointF(20, 130) });
    QVERIFY(std::abs(getPlacedWork({ QPointF(118, 62), QPointF(138, 62), QPointF(118, 82) }) / inTile - 1.0) < 0.01);
    QVERIFY(std::abs(getPlacedWork({ QPointF(20, 110), QPointF(100, 110), QPointF(20, 112) }) / getPlacedWork({ QPointF(20, 110), QPointF(20, 190), QPointF(22, 110) }) - 1.0) < 0.01);

    // The pixels of more layers count, by the area of the triangles and patches and not of their boxes: 100 layers over the page, or 100 thin ones along its diagonal
    const QRect largePage(0, 0, 1000, 1000);
    for (const bool isPatch : { false, true })
    {
        const auto getLayersWork = [&](double width)
        {
            // A rectangle along the diagonal of the page with the sides (h, -h) and (200 - h, 200 - h), where h = w / 2. Its box is the whole page.
            RasterTestMeshData layers;
            const double half = 0.5 * width;
            const std::array<QPointF, 4> corners = { QPointF(0, half), QPointF(half, 0), QPointF(200, 200 - half), QPointF(200 - half, 200) };
            for (int i = 0; i < 100; ++i)
            {
                if (isPatch)
                {
                    addPatch(layers, getStraightPoints({ corners[0], corners[1], corners[2], corners[3] }), getCornerColors());
                    continue;
                }
                for (const size_t corner : { size_t(0), size_t(1), size_t(2) })
                {
                    layers.addFlag(0).addPoint(corners[corner]).addColor({ 0, 0, 0 });
                }
            }
            return Page(writeMesh(isPatch ? "/ShadingType 6 /ColorSpace /DeviceRGB" : "/ShadingType 4 /ColorSpace /DeviceRGB", layers, 3), QSize(1000, 1000)).drawList->getSource(0).getWork(largePage);
        };

        // Its area is 2 h (200 - h), one unit has 5 pixels. A pixel costs 4 pixels of a fill.
        const double areaDifference = (100.0 * 150.0 - 10.0 * 195.0) * 25.0 * (isPatch ? 1.0 : 0.5);
        const double workDifference = double(getLayersWork(100.0) - getLayersWork(10.0)) / 100.0;
        QVERIFY2(std::abs(workDifference / (4.0 * areaDifference) - 1.0) < 0.1, qPrintable(QString("%1, area %2").arg(workDifference).arg(areaDifference)));
    }

    // One patch is as cheap as another object in the whole page and in one row of tiles; more rows of tiles have more work
    RasterTestMeshData pagePatch;
    addPatch(pagePatch, getStraightPoints({ QPointF(0, 0), QPointF(0, 200), QPointF(200, 200), QPointF(200, 0) }), getCornerColors());
    const Page pagePatchPage(writeMesh("/ShadingType 6 /ColorSpace /DeviceRGB", pagePatch, 3), QSize(1000, 1000));
    QCOMPARE(pagePatchPage.drawList->getSource(0).getWork(largePage), qint64(0));
    QCOMPARE(pagePatchPage.drawList->getSource(0).getWork(QRect(0, 0, 1000, 128)), qint64(0));
    QCOMPARE(pagePatchPage.drawList->getSource(0).getWork(QRect(0, 0, 128, 1000)), qint64(0));
    QVERIFY(isNear(getTriangleWork(20000, QRect(0, 0, 100, 200)), 0.6));
    QVERIFY(isNear(getTriangleWork(20000, QRect(0, 0, 200, 100)), 0.9));

    // The work of large triangles is divided evenly between the tiles
    RasterTestMeshData largeTriangles;
    for (int i = 0; i < 300; ++i)
    {
        for (const QPointF& point : { QPointF(0, 0), QPointF(200, 0), QPointF(0, 200), QPointF(200, 200), QPointF(200, 0), QPointF(0, 200) })
        {
            largeTriangles.addFlag(0).addPoint(point).addColor({ 0, 0, 0 });
        }
    }
    const Page largeTrianglePage(writeMesh("/ShadingType 4 /ColorSpace /DeviceRGB", largeTriangles, 3), QSize(1024, 1024));
    const pdf::PDFRasterSource& largeSource = largeTrianglePage.drawList->getSource(0);
    const double largeWork = double(largeSource.getWork(QRect(0, 0, 1024, 1024)));
    QVERIFY(largeWork > 0.0);
    QVERIFY(std::abs(double(largeSource.getWork(QRect(0, 0, 1024, 512))) / largeWork - 0.5) < 0.01);
    QVERIFY(std::abs(double(largeSource.getWork(QRect(256, 0, 256, 1024))) / largeWork - 0.25) < 0.01);

    // An ordinary patch over the page costs no more than another object. A random one is folded and has many cells, but only those on the page.
    const auto getPatchWork = [whole](const std::vector<QPointF>& points, double step)
    {
        RasterTestMeshData patch(-32768.0 * step, step);
        for (int i = 0; i < 100; ++i)
        {
            addPatch(patch, points, getCornerColors());
        }
        const Page patchPage(writeMesh("/ShadingType 6 /ColorSpace /DeviceRGB", patch, 3));
        return patchPage.drawList->getSource(0).getWork(whole);
    };
    std::vector<QPointF> points = getStraightPoints({ QPointF(20, 20), QPointF(20, 60), QPointF(60, 60), QPointF(60, 20) });
    const qint64 straightWork = getPatchWork(points, 1.0);
    points[1] += QPointF(-300, 0);
    const qint64 curvedWork = getPatchWork(points, 1.0);
    points = getStraightPoints({ QPointF(-1000000, -1000000), QPointF(-1000000, 1000000), QPointF(1000000, 1000000), QPointF(1000000, -1000000) });
    points[1] += QPointF(-600000, 0);
    const qint64 hugeWork = getPatchWork(points, 64.0);
    QVERIFY(straightWork > 0);
    QVERIFY2(curvedWork > 5 * straightWork, qPrintable(QString("%1, %2").arg(straightWork).arg(curvedWork)));
    QVERIFY2(hugeWork < qint64(10000000000), qPrintable(QString::number(hugeWork)));
}

void RasterShadingTest::cellsOfPattern_data()
{
    // Only by the operator: a pattern has the space of the page, not that of the cell
    QTest::addColumn<Page::Write>("write");
    addMeshRows();
    QTest::newRow("types 1 to 3") << Page::Write([](RasterTestPage& page)
    {
        page.add(page.addShading("/ShadingType 2 /ColorSpace /DeviceRGB /Coords [13 17 171 93] /BBox [5.3 6.7 180 190]" + getGradientFunction()) + " sh ");
        page.add(page.addShading("/ShadingType 3 /ColorSpace /DeviceRGB /Coords [60 140 10 140 130 35.7] /Extend [true false]" + getGradientFunction()) + " sh ");
        page.add(page.addShading("/ShadingType 1 /ColorSpace /DeviceRGB /Matrix [50 20 -30 40 120 30] /Function " + page.addStream("/FunctionType 4 /Domain [0 1 0 1] /Range [0 1 0 1 0 1]", "{ 2 copy mul sqrt }")) + " sh ");
    });
}

void RasterShadingTest::cellsOfPattern()
{
    // A shading in the cells of a tiling pattern, whose steps are not whole pixels, is the same as the shading drawn at each place
    QFETCH(Page::Write, write);
    const QTransform scale = QTransform::fromScale(0.25, 0.25);
    const double stepX = 47.3;
    const double stepY = 44.7;
    const Image pattern([&](RasterTestPage& page)
    {
        // The content of the cell is written to the page, where an empty clip hides it
        page.add("q 0 0 0 0 re W n ");
        const qsizetype position = page.getContent().size();
        page.add(RasterTestPage::concat(scale));
        write(page);
        const QByteArray content = page.getContent().mid(position);
        page.add(" Q /Pattern cs " + page.addTilingPattern("q " + content + " Q", QRectF(0, 0, 45, 42), stepX, stepY) + " scn 0 0 200 200 re f");
    });
    const Image expected([&](RasterTestPage& page)
    {
        for (int i = 0; i < 5; ++i)
        {
            for (int j = 0; j < 5; ++j)
            {
                page.add(" q " + RasterTestPage::concat(QTransform::fromTranslate(i * stepX, j * stepY)) + " 0 0 45 42 re W n " + RasterTestPage::concat(scale));
                write(page);
                page.add(" Q ");
            }
        }
    });
    QVERIFY2(pattern.errors.isEmpty() && expected.errors.isEmpty(), qPrintable((pattern.errors + expected.errors).join("; ")));
    QVERIFY(expected.isPainted());
    int differenceCount = 0;
    for (int y = 0; y < SIZE; ++y)
    {
        for (int x = 0; x < SIZE; ++x)
        {
            bool isSame = true;
            for (int channel = 0; channel < 4; ++channel)
            {
                isSame = isSame && std::abs(pattern.getValue(x, y, channel) - expected.getValue(x, y, channel)) < 2.0e-3;
            }
            differenceCount += isSame ? 0 : 1;
        }
    }

    // The center of a pixel on an edge can be on its other side by the rounding
    QVERIFY2(differenceCount < 40, qPrintable(QString::number(differenceCount)));
}

void RasterShadingTest::groupSpaces_data()
{
    QTest::addColumn<int>("type");
    QTest::addColumn<int>("space");
    static const char* const spaces[] = { "gray", "RGB", "CMYK", "ICC RGB", "ICC CMYK" };
    for (int type = 1; type <= 7; ++type)
    {
        for (int space = 0; space < 5; ++space)
        {
            QTest::addRow("type %d in %s", type, spaces[space]) << type << space;
        }
    }
}

void RasterShadingTest::groupSpaces()
{
    // The color of a pixel of the shading is that of a rectangle painted by this color, in every blending space of the page
    QFETCH(int, type);
    QFETCH(int, space);
    const auto setGroup = [space](RasterTestPage& page)
    {
        const QByteArray name = space == 0 ? QByteArray("/DeviceGray") : space == 1 ? QByteArray("/DeviceRGB") : space == 2 ? QByteArray("/DeviceCMYK") : space == 3 ? page.createIccBased(RasterTestProfiles::createWideRgb(), 3) : page.createIccBased(RasterTestProfiles::createCmyk(false, true), 4);
        page.setGroup("/CS " + name);
    };

    // The types 1 and 4 to 7 have the color (x / 200, y / 200, 0.3), the type 2 (x / 200, 0.5, 0.3) and the type 3 (r / 300, 0.5, 0.3)
    const Page page([&](RasterTestPage& p)
    {
        setGroup(p);
        const QByteArray function = " /Function " + RasterTestPage::createExponentialFunction({ 0, 0.5, 0.3 }, { 1, 0.5, 0.3 });
        if (type == 1)
        {
            p.add(p.addShading("/ShadingType 1 /ColorSpace /DeviceRGB /Domain [0 200 0 200] /Function " + p.addStream("/FunctionType 4 /Domain [0 200 0 200] /Range [0 1 0 1 0 1]", "{ 200 div exch 200 div exch 0.3 }")) + " sh");
        }
        else if (type <= 3)
        {
            p.add(p.addShading("/ColorSpace /DeviceRGB " + QByteArray(type == 2 ? "/ShadingType 2 /Coords [0 0 200 0]" : "/ShadingType 3 /Coords [0 0 0 0 0 300]") + function) + " sh");
        }
        else
        {
            const std::array<QPointF, 4> corners = { QPointF(0, 0), QPointF(0, 200), QPointF(200, 200), QPointF(200, 0) };
            const std::vector<Color> colors = { { 0, 0, 0.3 }, { 0, 1, 0.3 }, { 1, 1, 0.3 }, { 1, 0, 0.3 } };
            RasterTestMeshData mesh;
            if (type >= 6)
            {
                addPatch(mesh, type == 6 ? getStraightPoints(corners) : getTensorPoints([](int column, int row) { return QPointF(200.0 * column / 3.0, 200.0 * row / 3.0); }), colors);
            }
            else
            {
                for (const size_t i : { size_t(0), size_t(1), size_t(3), size_t(2) })
                {
                    if (type == 4)
                    {
                        mesh.addFlag(i == 2 ? 1 : 0);
                    }
                    mesh.addPoint(corners[i]).addColor(colors[i]);
                }
            }
            p.add(p.addMeshShading("/ShadingType " + QByteArray::number(type) + (type == 5 ? " /VerticesPerRow 2" : "") + " /ColorSpace /DeviceRGB", mesh, 3, type != 5) + " sh");
        }
    });
    QVERIFY(page.errors.empty());
    const std::vector<float> values = page.draw();
    const size_t channelCount = values.size() / (SIZE * SIZE);
    for (const QPoint& pixel : { QPoint(30, 160), QPoint(120, 70), QPoint(170, 180) })
    {
        const double x = pixel.x() + 0.5;
        const double y = pixel.y() + 0.5;
        const Color color = { type == 3 ? std::hypot(x, y) / 300.0 : x / 200.0, type == 2 || type == 3 ? 0.5 : y / 200.0, 0.3 };
        const Page expectedPage([&](RasterTestPage& p)
        {
            setGroup(p);
            p.add(RasterTestPage::numbers(color) + " rg 0 0 200 200 re f");
        });
        const std::vector<float> expected = expectedPage.draw();
        QCOMPARE(expected.size(), values.size());
        const size_t offset = (size_t(SIZE - 1 - pixel.y()) * SIZE + size_t(pixel.x())) * channelCount;
        for (size_t i = 0; i < channelCount; ++i)
        {
            QVERIFY2(std::abs(values[offset + i] - expected[offset + i]) < 2.0e-4f, qPrintable(QString("%1: %2, expected %3").arg(i).arg(values[offset + i]).arg(expected[offset + i])));
        }
    }
}

// ---------------------------------------------------------------------------------------------------------------------
//  Hostile documents
// ---------------------------------------------------------------------------------------------------------------------

void RasterShadingTest::nothingPainted_data()
{
    // Shadings that paint nothing by the specification: no error
    QTest::addColumn<QByteArray>("entries");
    QTest::addColumn<QByteArray>("matrix");
    const QByteArray function = getGradientFunction();
    QTest::newRow("axial, equal ends") << "/ShadingType 2 /Coords [50 60 50 60] /Extend [true true]" + function << QByteArray();
    QTest::newRow("radial, zero radii") << "/ShadingType 3 /Coords [50 60 0 150 60 0] /Extend [true true]" + function << QByteArray();
    QTest::newRow("radial, equal circles") << "/ShadingType 3 /Coords [50 60 20 50 60 20] /Extend [true true]" + function << QByteArray();
    QTest::newRow("singular matrix") << "/ShadingType 2 /Coords [0 0 200 0] /Extend [true true]" + function << QByteArray("1 2 2 4 0 0 cm ");
    QTest::newRow("zero matrix") << "/ShadingType 3 /Coords [0 0 0 0 0 100] /Extend [true true]" + function << QByteArray("0 0 0 0 0 0 cm ");
    QTest::newRow("singular matrix of the domain") << QByteArray("/ShadingType 1 /Matrix [100 0 0 0 0 0] /Function 1") << QByteArray();
    QTest::newRow("domain without an area") << QByteArray("/ShadingType 1 /Matrix [100 0 0 100 0 0] /Domain [0.5 0.5 0 1] /Function 1") << QByteArray();
    QTest::newRow("out of the page") << "/ShadingType 2 /Coords [300 0 400 0]" + function << QByteArray();
    QTest::newRow("no output") << "/ShadingType 2 /Coords [0 0 200 0] /ColorSpace [/Separation /None /DeviceRGB " + RasterTestPage::createExponentialFunction({ 0, 0, 0 }, { 1, 1, 1 }) + "] /Function " + RasterTestPage::createExponentialFunction({ 0 }, { 1 }) << QByteArray();
}

void RasterShadingTest::nothingPainted()
{
    QFETCH(QByteArray, entries);
    QFETCH(QByteArray, matrix);
    const auto write = [&](RasterTestPage& page)
    {
        QByteArray text = entries;
        if (text.endsWith("/Function 1"))
        {
            text.chop(1);
            text += page.addStream("/FunctionType 4 /Domain [0 1 0 1] /Range [0 1 0 1 0 1]", "{ 2 copy mul }");
        }
        page.add(matrix + page.addShading(text + (text.contains("/ColorSpace") ? "" : " /ColorSpace /DeviceRGB")) + " sh");
    };
    const Image image(write);

    // The recorder reports the matrix of the content
    QVERIFY2(image.errors.isEmpty() || !matrix.isEmpty(), qPrintable(image.errors.join("; ")));
    QVERIFY(!image.isPainted());
    QCOMPARE(Page(write).drawList->getElementCount(), 0);
}

void RasterShadingTest::wrongShadings_data()
{
    QTest::addColumn<QByteArray>("entries");
    QTest::addColumn<QByteArray>("data");
    QTest::addColumn<bool>("isPainted");
    const QByteArray axial = "/ShadingType 2 /ColorSpace /DeviceRGB /Coords [0 0 200 0] /Extend [true true] ";
    const QByteArray triangles = "/ShadingType 4 /ColorSpace /DeviceGray /BitsPerCoordinate 8 /BitsPerComponent 8 /BitsPerFlag 8 /Decode [0 255 0 255 0 1]";
    const QByteArray patches = "/ShadingType 6 /ColorSpace /DeviceGray /BitsPerCoordinate 8 /BitsPerComponent 8 /BitsPerFlag 8 /Decode [0 255 0 255 0 1]";
    const QByteArray triangle("\x00\x0a\x0a\x80\x00\x64\x0a\x80\x00\x0a\x64\x80", 12);
    const QByteArray patch = QByteArray("\x00\x14\x14\x14\x32\x14\x50\x14\x6e\x32\x6e\x50\x6e\x6e\x6e\x6e\x50\x6e\x32\x6e\x14\x50\x14\x32\x14\x80\x80\x80\x80", 29);
    QTest::newRow("function with two outputs") << axial + "/Function " + RasterTestPage::createExponentialFunction({ 0, 0 }, { 1, 1 }) << QByteArray() << false;
    QTest::newRow("three functions with three outputs") << axial + "/Function [" + RasterTestPage::createExponentialFunction({ 0, 0, 0 }, { 1, 1, 1 }) + RasterTestPage::createExponentialFunction({ 0, 0, 0 }, { 1, 1, 1 }) +
                                                               RasterTestPage::createExponentialFunction({ 0, 0, 0 }, { 1, 1, 1 }) + "]" << QByteArray() << false;
    QTest::newRow("function with one input") << "/ShadingType 1 /ColorSpace /DeviceRGB /Matrix [200 0 0 200 0 0]" + getGradientFunction() << QByteArray() << false;
    QTest::newRow("function with an error") << axial + "/Function 1" << QByteArray("{ pop 0 0 }") << true;
    QTest::newRow("function with an error in the start") << axial + "/Domain [1 3] /Function 1" << QByteArray("{ dup 1 eq { pop 0 } { dup dup } ifelse }") << true;
    QTest::newRow("function with an error in the middle") << axial + "/Domain [1 3] /Function 1" << QByteArray("{ dup 2 eq { pop 0 } { dup dup } ifelse }") << true;
    QTest::newRow("function with an error in the end") << axial + "/Domain [1 3] /Function 1" << QByteArray("{ dup 3 eq { pop 0 } { dup dup } ifelse }") << true;
    QTest::newRow("function with an error in the half") << axial + "/Domain [1 3] /Function 1" << QByteArray("{ dup 2 gt { pop 0 } { dup dup } ifelse }") << true;
    QTest::newRow("function of two inputs with an error in the end") << QByteArray("/ShadingType 1 /ColorSpace /DeviceRGB /Matrix [100 0 0 100 -100 -500] /Domain [1 3 5 7] /Function 1") << QByteArray("{ 7 eq { pop } { dup dup } ifelse }") << true;
    QTest::newRow("wrong background") << axial + "/Background [1 0]" + getGradientFunction() << QByteArray() << false;
    QTest::newRow("mesh with two functions") << "/ShadingType 4 /ColorSpace /DeviceRGB" + triangles.mid(38) + " /Function [" + RasterTestPage::createExponentialFunction({ 0 }, { 1 }) + RasterTestPage::createExponentialFunction({ 0 }, { 1 }) + "]" << triangle << false;
    QTest::newRow("triangle, wrong flag") << triangles << triangle + QByteArray("\x03\xc8\xc8\x80", 4) + triangle << true;
    QTest::newRow("triangle, not complete") << triangles << triangle + QByteArray("\x00\xc8\xc8\x80", 4) << true;
    QTest::newRow("lattice with one row") << "/ShadingType 5 /VerticesPerRow 4" + triangles.mid(14) << triangle << false;
    QTest::newRow("patch, first flag") << patches << QByteArray("\x01", 1) + patch.mid(1) << false;
    QTest::newRow("patch, not complete") << patches << patch + patch.left(20) << true;
    QTest::newRow("patch, too short") << patches << patch.left(28) << false;
}

void RasterShadingTest::wrongShadings()
{
    // An error, each one is reported once (the recorder reports a wrong background too), and what is right is painted
    QFETCH(QByteArray, entries);
    QFETCH(QByteArray, data);
    QFETCH(bool, isPainted);
    const auto write = [&](RasterTestPage& page)
    {
        QByteArray text = entries;
        if (text.endsWith("/Function 1"))
        {
            text.chop(1);
            text += page.addStream(QByteArray("/FunctionType 4 /Domain ") + (text.contains("/Domain [1 3 5 7]") ? "[1 3 5 7]" : text.contains("/Domain") ? "[1 3]" : "[0 1]") + " /Range [0 1 0 1 0 1]", data);
        }
        const QByteArray shading = page.addResource("Shading", entries.contains("/Decode") ? page.addStream(text, data) : page.addObject("<< " + text + " >>"));

        // Twice, the error is reported once
        page.add("/Pattern cs " + page.addPatternOfShading(shading) + " scn 0 0 200 200 re f 0 0 10 10 re f");
    };
    const Image image(write);
    QVERIFY(!image.errors.isEmpty());
    if (!entries.contains("/Background"))
    {
        QCOMPARE(image.errors.size(), 1);
    }
    QCOMPARE(image.isPainted(), isPainted);
    if (QByteArray(QTest::currentDataTag()) == "function with an error in the half")
    {
        // The inputs from 1 to 2 give 1 by the range of the function, a failed function gives zeros, also after a right color in the same tile
        QVERIFY(image.getValue(50, 100, 0) == 1.0 && image.getValue(50, 100, 2) == 1.0);
        QVERIFY(image.getValue(110, 100, 0) == 0.0 && image.getValue(110, 100, 1) == 0.0 && image.getValue(110, 100, 2) == 0.0);
    }
    if (entries.contains("/Decode") && isPainted)
    {
        QVERIFY(image.getAlpha(40, 40) == 1.0 && image.getAlpha(150, 150) == 0.0);
    }
}

void RasterShadingTest::missingPattern()
{
    // A scene not made by the recorder: a shading without a pattern, and a number that no shading has
    const Page page([](RasterTestPage& p) { p.add(p.addShading("/ShadingType 2 /ColorSpace /DeviceRGB /Coords [0 0 200 0]" + getGradientFunction()) + " sh"); });
    QCOMPARE(page.drawList->getElementCount(), 1);
    for (const bool isMissing : { false, true })
    {
        pdf::PDFRasterScene scene = *page.scene;
        if (isMissing)
        {
            scene.shadings.clear();
        }
        else
        {
            scene.shadings[0].pattern = nullptr;
        }
        const pdf::PDFRasterDrawList drawList(scene, page.settings);
        QCOMPARE(drawList.getErrors().size(), 1);
        QCOMPARE(drawList.getElementCount(), 0);
    }

    // The recorder leaves out a singular matrix, here it is not an error: the shading is a line
    pdf::PDFRasterScene scene = *page.scene;
    scene.shadings[0].matrix = QTransform(1, 2, 2, 4, 0, 0);
    const pdf::PDFRasterDrawList drawList(scene, page.settings);
    QVERIFY(drawList.isValid() && drawList.getErrors().empty());
    QCOMPARE(drawList.getElementCount(), 0);
}

void RasterShadingTest::limits_data()
{
    // Three triangles or patches beside each other. Over a limit, nothing of them is painted, with one exception: the patches are divided less.
    QTest::addColumn<int>("limit");
    QTest::addColumn<bool>("isPatch");
    QTest::newRow("vertices") << 0 << false;
    QTest::newRow("patches") << 1 << true;
    QTest::newRow("cells") << 2 << true;
    QTest::newRow("coordinates of triangles") << 3 << false;
    QTest::newRow("coordinates of patches") << 3 << true;
    QTest::newRow("vertical coordinates of triangles") << 4 << false;
    QTest::newRow("vertical coordinates of patches") << 4 << true;
}

void RasterShadingTest::limits()
{
    // The items are moved to the right by 50, each with a curved edge, and each fills 60 x 100 units
    QFETCH(int, limit);
    QFETCH(bool, isPatch);
    RasterTestMeshData mesh;
    for (int i = 0; i < 3; ++i)
    {
        const double x = 10.0 + 60.0 * i;
        const Color color = { i == 0 ? 1.0 : 0.0, i == 1 ? 1.0 : 0.0, i == 2 ? 1.0 : 0.0 };
        const auto getPoint = [limit](const QPointF& point) { return limit == 4 ? QPointF(point.y(), 200.0 - point.x()) : point; };
        if (isPatch)
        {
            std::vector<QPointF> points = getStraightPoints({ QPointF(x, 30), QPointF(x, 130), QPointF(x + 60, 130), QPointF(x + 60, 30) });
            points[4] += QPointF(0, 40);
            points[5] += QPointF(0, 40);
            std::transform(points.begin(), points.end(), points.begin(), getPoint);
            addPatch(mesh, points, { color, color, color, color });
        }
        else
        {
            for (const QPointF& point : { QPointF(x, 30), QPointF(x + 60, 30), QPointF(x, 130) })
            {
                mesh.addFlag(0).addPoint(getPoint(point)).addColor(color);
            }
        }
    }
    const auto getAlpha = [limit](const Image& image, int x, int y) { return limit == 4 ? image.getAlpha(y, SIZE - 1 - x) : image.getAlpha(x, y); };

    const auto draw = [&](bool isOver)
    {
        // The exact limit, and one less
        pdf::PDFRasterShadingLimits limits;
        const int difference = isOver ? 1 : 0;
        switch (limit)
        {
            case 0:
                limits.vertexCount = size_t(9 - difference);
                break;
            case 1:
                limits.patchCount = size_t(3 - difference);
                break;
            case 2:
                limits.cellCount = isOver ? 3 : 100000;
                limits.pixelsOfCell = isOver ? 100000 : 16;
                break;
            default:
                limits.coordinate = isOver ? 189.0 : 200.0;
                break;
        }
        return Image(writeMesh(QByteArray("/ShadingType ") + (isPatch ? "6" : "4") + " /ColorSpace /DeviceRGB", mesh, 3), limits);
    };
    const Image complete = draw(false);
    QVERIFY2(complete.errors.isEmpty(), qPrintable(complete.errors.join("; ")));
    QVERIFY(getAlpha(complete, 20, 50) == 1.0 && getAlpha(complete, 80, 50) == 1.0 && getAlpha(complete, 140, 50) == 1.0);
    const Image limited = draw(true);
    QCOMPARE(limited.errors.size(), 1);
    QCOMPARE(limited.isPainted(), limit == 2);
    QCOMPARE(getAlpha(limited, 80, 50), limit == 2 ? 1.0 : 0.0);
    if (limit == 2)
    {
        // No division at all is still more than the limit
        pdf::PDFRasterShadingLimits limits;
        limits.cellCount = 1;
        limits.pixelsOfCell = 100000;
        const Image image(writeMesh("/ShadingType 6 /ColorSpace /DeviceRGB", mesh, 3), limits);
        QCOMPARE(image.errors.size(), 1);
        QVERIFY(image.getAlpha(20, 50) == 1.0 && image.getAlpha(80, 50) == 1.0 && image.getAlpha(140, 50) == 1.0 && image.getAlpha(40, 150) == 0.0);
    }
    if (limit == 2)
    {
        // Without any division, the curve is a line. The common edges stay common.
        QVERIFY(complete.getAlpha(40, 150) == 1.0 && limited.getAlpha(40, 150) == 0.0 && limited.getAlpha(40, 128) == 1.0);
        QVERIFY(limited.getAlpha(69, 60) == 1.0 && limited.getAlpha(70, 60) == 1.0);
    }
}

void RasterShadingTest::limitOfTensorPatches()
{
    // The type 7 has the limit of the patches, not that of the vertices
    RasterTestMeshData mesh;
    for (int i = 0; i < 3; ++i)
    {
        addPatch(mesh, getTensorPoints([i](int column, int row) { return QPointF(10.0 + 60.0 * i + 15.0 * column, 30.0 + 30.0 * row); }), getCornerColors());
    }
    for (const size_t patchCount : { 2, 3 })
    {
        pdf::PDFRasterShadingLimits limits;
        limits.vertexCount = 5 - patchCount;
        limits.patchCount = patchCount;
        const Image image(writeMesh("/ShadingType 7 /ColorSpace /DeviceRGB", mesh, 3), limits);
        QCOMPARE(image.isPainted(), patchCount == 3);
        QCOMPARE(image.errors.isEmpty(), patchCount == 3);
    }
}

void RasterShadingTest::largePage_data()
{
    QTest::addColumn<bool>("isPatch");
    QTest::newRow("one patch over the page") << true;
    QTest::newRow("conical gradient of 360 triangles") << false;
}

void RasterShadingTest::largePage()
{
    // An ordinary mesh is complete at every size of the picture
    QFETCH(bool, isPatch);
    RasterTestMeshData mesh(-128.0, 1.0 / 128.0);
    if (isPatch)
    {
        std::vector<QPointF> points = getStraightPoints({ QPointF(-10, -10), QPointF(-10, 210), QPointF(210, 210), QPointF(210, -10) });
        points[1] += QPointF(-60, 0);
        addPatch(mesh, points, getCornerColors());
    }
    else
    {
        const auto getPoint = [](int i) { return QPointF(100.0 + 150.0 * std::cos(i * M_PI / 180.0), 100.0 + 150.0 * std::sin(i * M_PI / 180.0)); };
        for (int i = 0; i < 360; ++i)
        {
            const Color color = { i / 360.0, 1.0 - i / 360.0, 0.5 };
            mesh.addFlag(0).addPoint(QPointF(100, 100)).addColor(color).addFlag(0).addPoint(getPoint(i)).addColor(color).addFlag(0).addPoint(getPoint(i + 1)).addColor(color);
        }
    }
    for (const int size : { 1000, 10000, 47000 })
    {
        const Page page(writeMesh(isPatch ? "/ShadingType 6 /ColorSpace /DeviceRGB" : "/ShadingType 4 /ColorSpace /DeviceRGB", mesh, 3), QSize(size, size));
        QVERIFY2(page.errors.empty(), qPrintable(page.errors.empty() ? QString() : page.errors.front().message));
        QCOMPARE(page.drawList->getElementCount(), 1);
        RasterShadingTestCounter counter;
        pdf::PDFTileRenderer renderer(*page.drawList, counter);
        for (const double position : { 0.0, 0.3, 0.5, 0.99 })
        {
            QVERIFY(renderer.draw(QRect(int(position * size), int(0.7 * size), 1, 1)));
            QVERIFY(renderer.draw(QRect(int(0.2 * size), int(position * size), 1, 1)));
        }
        QVERIFY(counter.fullCount > 0);
        QCOMPARE(counter.otherCount, qint64(0));
    }
}

void RasterShadingTest::canceled_data()
{
    QTest::addColumn<int>("type");
    QTest::newRow("triangles") << 4;
    QTest::newRow("lattice") << 5;
    QTest::newRow("patches") << 6;
}

void RasterShadingTest::canceled()
{
    // The operation control is asked during the preparation and during the drawing of one tile: a canceled operation ends at its next question
    QFETCH(int, type);
    std::mt19937 random(3);
    RasterTestMeshData mesh;
    const int count = type == 6 ? 9000 : 60000;
    for (int i = 0; i < count; ++i)
    {
        const QPointF position(random() % 150, random() % 150);
        if (type == 6)
        {
            addPatch(mesh, getStraightPoints({ position, position + QPointF(0, 20), position + QPointF(25, 30), position + QPointF(20, 0) }), { { 0, 0, 0 }, { 0, 1, 0 }, { 1, 1, 0 }, { 1, 0, 0 } });
            continue;
        }
        if (type == 4)
        {
            mesh.addFlag(0);
        }
        mesh.addPoint(position + QPointF(random() % 40, random() % 40)).addColor({ (random() % 100) / 99.0, 0, 0 });
    }
    const Page::Write write = writeMesh("/ShadingType " + QByteArray::number(type) + (type == 5 ? " /VerticesPerRow 100" : "") + " /ColorSpace /DeviceRGB", mesh, 3, type != 5);
    const RasterShadingTestControl unlimited(std::numeric_limits<int>::max());
    const Page page(write, QSize(200, 200), 256, pdf::PDFRasterShadingLimits(), &unlimited);
    QVERIFY(page.drawList->isValid());
    QVERIFY2(unlimited.getCount() > 15, qPrintable(QString::number(unlimited.getCount())));
    for (int allowedCount = 0; allowedCount < unlimited.getCount(); allowedCount += 1 + unlimited.getCount() / 20)
    {
        const RasterShadingTestControl control(allowedCount);
        const Page canceledPage(write, QSize(200, 200), 256, pdf::PDFRasterShadingLimits(), &control);
        QVERIFY(!canceledPage.drawList->isValid());

        // Each level of the calls and each thread can ask once more
        QVERIFY2(control.getCount() < allowedCount + 80, qPrintable(QString("%1 after %2").arg(control.getCount()).arg(allowedCount)));
    }

    RasterShadingTestCounter counter;
    pdf::PDFTileRenderer renderer(*page.drawList, counter);
    const RasterShadingTestControl drawing(std::numeric_limits<int>::max());
    QVERIFY(renderer.draw(QRect(0, 0, 200, 200), &drawing));
    QVERIFY2(drawing.getCount() > 15, qPrintable(QString::number(drawing.getCount())));
    const RasterShadingTestControl canceledDrawing(5);
    QVERIFY(!renderer.draw(QRect(0, 0, 200, 200), &canceledDrawing));
    QVERIFY2(canceledDrawing.getCount() < 15, qPrintable(QString::number(canceledDrawing.getCount())));
}

void RasterShadingTest::budget()
{
    // One mesh with ten matrices is read and kept once, only the triangles on the page are kept for each matrix: 60000 vertices with 32 bytes with their part of the
    // triangles, 20000 triangles with 40 bytes. The meshes over the budget of the page are refused.
    std::mt19937 random(3);
    RasterTestMeshData mesh;
    for (int i = 0; i < 20000; ++i)
    {
        const QPointF position(random() % 150, random() % 150);
        for (const QPointF& point : { QPointF(0, 0), QPointF(10, 0), QPointF(0, 10) })
        {
            mesh.addFlag(0).addPoint(position + point).addColor({ (random() % 100) / 99.0 });
        }
    }
    const Page page([&mesh](RasterTestPage& p)
    {
        const QByteArray shading = p.addMeshShading("/ShadingType 4 /ColorSpace /DeviceGray", mesh, 1);
        for (int i = 0; i < 10; ++i)
        {
            p.add("q " + RasterTestPage::concat(QTransform::fromTranslate(i, 0)) + shading + " sh Q");
        }
    });
    QVERIFY(page.errors.empty());
    QCOMPARE(page.drawList->getElementCount(), 10);
    const auto getResult = [&page](const std::function<void(pdf::PDFRasterDrawListSettings&)>& change)
    {
        pdf::PDFRasterDrawListSettings settings = page.settings;
        change(settings);
        const pdf::PDFRasterDrawList drawList(*page.scene, settings);
        return drawList.isValid() ? std::pair(drawList.getElementCount(), int(drawList.getErrors().size())) : std::pair(-1, -1);
    };
    const qint64 dataSize = 60000 * 32;
    const qint64 itemSize = 20000 * 40;
    QCOMPARE(getResult([&](pdf::PDFRasterDrawListSettings& settings) { settings.maximumPreparationMemory = 2 * dataSize + 10 * itemSize; }), std::pair(10, 0));
    const auto [count, errorCount] = getResult([&](pdf::PDFRasterDrawListSettings& settings) { settings.maximumPreparationMemory = dataSize + 5 * itemSize; });
    QVERIFY2(count >= 3 && count <= 5, qPrintable(QString::number(count)));
    QCOMPARE(errorCount, 1);
    QCOMPARE(getResult([&](pdf::PDFRasterDrawListSettings& settings) { settings.maximumPreparationMemory = dataSize / 2; }), std::pair(0, 1));
    QCOMPARE(getResult([&](pdf::PDFRasterDrawListSettings& settings) { settings.maximumPreparationWork = 20000 * 100; }), std::pair(0, 1));

    // The search of the cells of patches takes the time of the preparation too
    RasterTestMeshData patches(-256.0, 1.0 / 128.0);
    for (int i = 0; i < 4; ++i)
    {
        std::vector<QPointF> points = getStraightPoints({ QPointF(20, 20), QPointF(20, 180), QPointF(180, 180), QPointF(180, 20) });
        points[1] += QPointF(-100, 0);
        points[2] += QPointF(150, 0);
        points[7] += QPointF(60, 0);
        addPatch(patches, points, getCornerColors());
    }
    const Page patchPage(writeMesh("/ShadingType 6 /ColorSpace /DeviceRGB", patches, 3), QSize(4000, 4000));
    QVERIFY(patchPage.errors.empty());
    pdf::PDFRasterDrawListSettings patchSettings = patchPage.settings;
    patchSettings.maximumPreparationWork = 100000;
    const pdf::PDFRasterDrawList refusedPatches(*patchPage.scene, patchSettings);
    QCOMPARE(refusedPatches.getElementCount(), 0);
    QCOMPARE(refusedPatches.getErrors().size(), 1);

    // The time of the patches ends among them
    RasterTestMeshData smallPatches;
    for (int i = 0; i < 5000; ++i)
    {
        const QPointF p(i % 100 * 2, i / 100 * 2);
        std::vector<QPointF> points = getStraightPoints({ p, p + QPointF(0, 2), p + QPointF(2, 2), p + QPointF(2, 0) });
        points[1] += QPointF(0.5, 0);
        addPatch(smallPatches, points, getCornerColors());
    }
    const Page smallPage(writeMesh("/ShadingType 6 /ColorSpace /DeviceRGB", smallPatches, 3));
    QVERIFY(smallPage.errors.empty());
    pdf::PDFRasterDrawListSettings smallSettings = smallPage.settings;
    const pdf::PDFShadingMeshData smallData = static_cast<const pdf::PDFType4567Shading*>(smallPage.scene->shadings[0].pattern->getShadingPattern())->readMeshData(5000);
    smallSettings.maximumPreparationWork = qint64(smallData.getMemorySize()) + 5000 * 128;
    const pdf::PDFRasterDrawList smallList(*smallPage.scene, smallSettings);
    QCOMPARE(smallList.getElementCount(), 0);
    QCOMPARE(smallList.getErrors().size(), 1);

    // The cells of patches with only a few of them count too
    pdf::PDFRasterShadingLimits smallLimits;
    smallLimits.cellCount = 4000;
    smallLimits.pixelsOfCell = 1000000;
    QCOMPARE(Page(writeMesh("/ShadingType 6 /ColorSpace /DeviceRGB", smallPatches, 3), QSize(200, 200), 128, smallLimits).errors.size(), 1);

    // One mesh has one error: that it is divided less, or that it is not painted. It is painted once, so nothing is said about a repetition.
    std::mt19937 patchRandom(7);
    RasterTestMeshData randomPatches;
    for (int i = 0; i < 3000; ++i)
    {
        std::vector<QPointF> points;
        for (int j = 0; j < 12; ++j)
        {
            points.push_back(QPointF(patchRandom() % 200, patchRandom() % 200));
        }
        addPatch(randomPatches, points, getCornerColors());
    }
    const Page randomPage(writeMesh("/ShadingType 6 /ColorSpace /DeviceRGB", randomPatches, 3), QSize(1000, 1000));
    QCOMPARE(randomPage.drawList->getElementCount(), 1);
    QCOMPARE(randomPage.errors.size(), 1);
    QVERIFY(randomPage.errors.front().message.contains("simplified"));
    pdf::PDFRasterDrawListSettings randomSettings = randomPage.settings;
    randomSettings.maximumWork = 1000000;
    const pdf::PDFRasterDrawList refusedList(*randomPage.scene, randomSettings);
    QCOMPARE(refusedList.getElementCount(), 0);
    QCOMPARE(refusedList.getErrors().size(), 1);
    QVERIFY(refusedList.getErrors().front().message.contains("not painted") && !refusedList.getErrors().front().message.contains("repeated"));

    // The time is taken for the reading, for the triangles and for the search of the outer edges: it ends in each of them. The first one paints all ten.
    const qint64 readWork = 60000 * 36;
    for (const auto& [preparationWork, expectedCount] : { std::pair(qint64(1) << 33, 10), std::pair(readWork + 20000 * qint64(256 + 256), 0), std::pair(readWork + 20000 * qint64(128), 0), std::pair(readWork / 2, 0) })
    {
        QCOMPARE(getResult([&](pdf::PDFRasterDrawListSettings& settings) { settings.maximumPreparationWork = preparationWork; }), std::pair(expectedCount, expectedCount > 0 ? 0 : 1));
    }

    // The time of the drawing is limited for the whole page too
    const qint64 work = page.drawList->getSource(0).getWork(QRect(0, 0, 200, 200));
    QCOMPARE(getResult([&](pdf::PDFRasterDrawListSettings& settings) { settings.maximumWork = 7 * work / 2; }), std::pair(3, 1));
}

void RasterShadingTest::hugeCoordinates_data()
{
    // /Decode is the only thing that says how large the numbers are, also for the matrix
    QTest::addColumn<double>("size");
    QTest::addColumn<int>("type");
    QTest::addColumn<int>("errorCount");
    for (const int type : { 4, 5, 6, 7 })
    {
        QTest::addRow("type %d, 10^6", type) << 1.0e6 << type << 0;
        QTest::addRow("type %d, 10^11", type) << 1.0e11 << type << 0;
        QTest::addRow("type %d, 10^13", type) << 1.0e13 << type << 1;
        QTest::addRow("type %d, 10^200", type) << 1.0e200 << type << 1;
    }
}

void RasterShadingTest::hugeCoordinates()
{
    // Random points in a huge area. The time is limited by the counted work, nothing overflows; at most one error says that something is left out.
    QFETCH(double, size);
    QFETCH(int, type);
    QFETCH(int, errorCount);
    std::mt19937 random(11);
    Bits bits;
    for (int i = 0; i < 45; ++i)
    {
        const int pointCount = type <= 5 ? 1 : type == 6 ? 12 : 16;
        if (type != 5)
        {
            bits.add(0, 8);
        }
        for (int j = 0; j < 2 * pointCount; ++j)
        {
            // Many points close to the middle, where the page is
            bits.add(random() % 3 == 0 ? 2147483648u + random() % 1000 : random(), 32);
        }
        for (int j = 0; j < (type <= 5 ? 1 : 4); ++j)
        {
            bits.add(random() % 256, 8);
        }
    }
    QElapsedTimer timer;
    timer.start();
    const Image image([&](RasterTestPage& page)
    {
        page.add(page.addResource("Shading", page.addStream("/ShadingType " + QByteArray::number(type) + " /ColorSpace /DeviceGray /BitsPerCoordinate 32 /BitsPerComponent 8" + (type == 5 ? " /VerticesPerRow 5" : " /BitsPerFlag 8") + " /Decode [" +
                                                            QByteArray::number(-size, 'f', 0) + " " + QByteArray::number(size, 'f', 0) + " " + QByteArray::number(-size, 'f', 0) + " " + QByteArray::number(size, 'f', 0) + " 0 1]", bits.getData())) + " sh");
    });
    QVERIFY2(image.errors.size() == errorCount, qPrintable(image.errors.join("; ")));
    QCOMPARE(image.isPainted(), errorCount == 0);
    for (int y = 0; y < SIZE; ++y)
    {
        for (int x = 0; x < SIZE; ++x)
        {
            for (int channel = 0; channel < 4; ++channel)
            {
                const double value = image.getValue(x, y, channel);
                QVERIFY(value >= 0.0 && value <= 1.0);
            }
        }
    }
    QVERIFY2(timer.elapsed() < 20000 * qMax(1, qEnvironmentVariableIntValue("PDF4QT_TEST_TIMEOUT_FACTOR")), qPrintable(QString("%1 ms").arg(timer.elapsed())));
}

void RasterShadingTest::manyFunctions()
{
    // A stitching function with 5000 parts, each with another gray: the color of the pixel x is that of the part x * 25
    constexpr int COUNT = 5000;
    QByteArray bounds;
    QByteArray encode;
    QByteArray functions;
    for (int i = 0; i < COUNT; ++i)
    {
        bounds += i > 0 ? RasterTestPage::number(double(i) / COUNT) + " " : QByteArray();
        encode += "0 1 ";
        const double gray = (i % 251) / 250.0;
        functions += RasterTestPage::createExponentialFunction({ gray }, { gray }) + " ";
    }
    const Image image([&](RasterTestPage& page) { page.add(page.addShading("/ShadingType 2 /ColorSpace /DeviceGray /Coords [0 0 200 0] /Function << /FunctionType 3 /Domain [0 1] /Bounds [" + bounds + "] /Encode [" + encode + "] /Functions [" + functions + "] >>") + " sh"); });
    QVERIFY(image.errors.isEmpty());
    for (int x = 0; x < SIZE; ++x)
    {
        // The center of the pixel is in the middle of its part
        const int part = x * 25 + 12;
        QVERIFY(std::abs(image.getValue(x, 100, 0) - (part % 251) / 250.0) < 1.0e-5);
    }
}

QTEST_MAIN(RasterShadingTest)

#include "tst_rastershadingtest.moc"
