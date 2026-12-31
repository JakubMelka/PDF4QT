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

// The mesh of the shadings of types 4 to 7 (PDFRasterShadingMesh) alone, with its arrays, limits and questions of the operation control. The expected values are computed
// from the geometry (ISO 32000-2, 8.7.4.5.5 - 8.7.4.5.8) and from the contract of PDFRasterShadingLimits. The arrays have a guard on both sides.

#include <QtTest>

#include "pdfcms.h"
#include "pdfcolorspaces.h"
#include "pdfdocument.h"
#include "pdfoperationcontrol.h"
#include "pdfrasterdrawlist.h"
#include "pdfrasterscene.h"
#include "pdfrastershadingmesh.h"
#include "pdfrastersink.h"
#include "pdftilerenderer.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <functional>
#include <limits>
#include <memory>
#include <random>
#include <vector>

using namespace pdf;

/// Data of a mesh in pixels
class RasterShadingMeshTestData
{
public:
    using Color = std::vector<float>;

    explicit RasterShadingMeshTestData(bool isPatchMesh, size_t componentCount = 1)
    {
        m_data.isPatchMesh = isPatchMesh;
        m_data.componentCount = componentCount;
    }

    void addTriangle(const std::array<QPointF, 3>& points, const std::array<Color, 3>& colors)
    {
        for (size_t i = 0; i < points.size(); ++i)
        {
            m_data.triangles.push_back(uint32_t(m_data.points.size()));
            m_data.points.push_back(points[i]);
            addColor(colors[i]);
        }
    }

    void addTriangle(const std::array<QPointF, 3>& points, float value)
    {
        const Color color(m_data.componentCount, value);
        addTriangle(points, { color, color, color });
    }

    /// Two triangles of one color
    void addRectangle(const QRectF& rect, float value)
    {
        addTriangle({ rect.topLeft(), rect.topRight(), rect.bottomLeft() }, value);
        addTriangle({ rect.topRight(), rect.bottomRight(), rect.bottomLeft() }, value);
    }

    /// The vertices are common to the triangles
    void addLattice(int columnCount, int rowCount, const std::function<QPointF(int column, int row)>& getPoint)
    {
        const uint32_t begin = uint32_t(m_data.points.size());
        for (int row = 0; row <= rowCount; ++row)
        {
            for (int column = 0; column <= columnCount; ++column)
            {
                m_data.points.push_back(getPoint(column, row));
                addColor(Color(m_data.componentCount, 0.5f));
            }
        }
        for (int row = 0; row < rowCount; ++row)
        {
            for (int column = 0; column < columnCount; ++column)
            {
                const uint32_t a = begin + uint32_t(row * (columnCount + 1) + column);
                const uint32_t c = a + uint32_t(columnCount + 1);
                m_data.triangles.insert(m_data.triangles.end(), { a, a + 1, c, a + 1, c + 1, c });
            }
        }
    }

    /// The corners have the colors 0, 1/4, 1/2 and 3/4
    /// \param getPoint The control point of the column u and of the row v
    void addPatch(const std::function<QPointF(int column, int row)>& getPoint)
    {
        for (int column = 0; column < 4; ++column)
        {
            for (int row = 0; row < 4; ++row)
            {
                m_data.points.push_back(getPoint(column, row));
            }
        }
        for (int corner = 0; corner < 4; ++corner)
        {
            addColor(Color(m_data.componentCount, 0.25f * float(corner)));
        }
    }

    std::shared_ptr<const PDFShadingMeshData> getData() const { return std::make_shared<PDFShadingMeshData>(m_data); }

private:
    void addColor(const Color& color) { m_data.colors.insert(m_data.colors.end(), color.cbegin(), color.cend()); }

    PDFShadingMeshData m_data;
};

/// Counts the questions and answers yes from the given one, or from the time when it is said
class RasterShadingMeshTestControl : public PDFOperationControl
{
public:
    explicit RasterShadingMeshTestControl(int allowedCount = std::numeric_limits<int>::max()) : m_allowedCount(allowedCount) { }

    virtual bool isOperationCanceled() const override { return ++m_count > m_allowedCount; }
    void cancel() { m_allowedCount = 0; }
    int getCount() const { return m_count; }

private:
    std::atomic_int m_allowedCount;
    mutable std::atomic_int m_count = 0;
};

/// A prepared mesh and its picture drawn by tiles
class RasterShadingMeshTestImage
{
public:
    struct Settings
    {
        QSize size = QSize(200, 200);
        int tileSize = 64;
        PDFRasterShadingLimits limits;
        qint64 preparationWork = qint64(1) << 33;
        const PDFOperationControl* operationControl = nullptr;  ///< Of the preparation
        PDFTileRenderer* renderer = nullptr;                    ///< Asked by the drawing
    };

    explicit RasterShadingMeshTestImage(const RasterShadingMeshTestData& data, const Settings& settings) :
        m_settings(settings),
        m_data(data.getData()),
        m_page(QPoint(0, 0), settings.size)
    {
        PDFRasterDrawListSettings drawListSettings;
        drawListSettings.maximumPreparationWork = settings.preparationWork;
        PDFRasterPreparation preparation(drawListSettings);
        m_mesh = std::make_unique<PDFRasterShadingMesh>(m_data, QTransform(), m_page, settings.tileSize, settings.limits, preparation, settings.operationControl);
    }

    explicit RasterShadingMeshTestImage(const RasterShadingMeshTestData& data) : RasterShadingMeshTestImage(data, Settings()) { }

    /// Draws all tiles of the page
    void draw()
    {
        for (int y = 0; y < m_page.height(); y += m_settings.tileSize)
        {
            for (int x = 0; x < m_page.width(); x += m_settings.tileSize)
            {
                draw(QRect(x, y, m_settings.tileSize, m_settings.tileSize).intersected(m_page));
            }
        }
    }

    void draw(const QRect& area)
    {
        const size_t pixelCount = size_t(m_page.width()) * size_t(m_page.height());
        m_alphas.resize(pixelCount, 0.0f);
        m_colors.resize(pixelCount * m_data->componentCount, 0.0f);

        // The working memory has other values before the drawing
        const int rowLength = (area.width() + 15) / 16 * 16;
        const size_t count = size_t(rowLength) * size_t(area.height());
        Array<int> items(count, 7);
        Array<int> marks(count, 1);

        Array<int> rows(2 * size_t(area.height()), 1);
        Array<float> u(count, 0.5f);
        Array<float> v(count, 0.5f);
        Array<quint64> samples(count, 5);
        PDFRasterShadingMesh::Pixels pixels;
        pixels.area = area;
        pixels.rowLength = rowLength;
        pixels.items = items.getData();
        pixels.u = u.getData();
        pixels.v = v.getData();
        pixels.samples = samples.getData();
        pixels.marks = marks.getData();
        pixels.rows = rows.getData();
        pixels.renderer = m_settings.renderer;
        m_mesh->draw(pixels);
        isGuarded = isGuarded && items.isGuarded() && marks.isGuarded() && rows.isGuarded() && u.isGuarded() && v.isGuarded() && samples.isGuarded();

        for (int y = 0; y < area.height(); ++y)
        {
            for (int x = 0; x < area.width(); ++x)
            {
                const size_t source = size_t(y) * size_t(rowLength) + size_t(x);
                markCount += pixels.marks[source] != 0 ? 1 : 0;
                const int item = pixels.items[source];
                if (item == PDFRasterShadingMesh::Pixels::NOTHING)
                {
                    continue;
                }
                const size_t target = size_t(area.top() + y) * size_t(m_page.width()) + size_t(area.left() + x);
                m_alphas[target] = float(std::popcount(pixels.samples[source])) / 64.0f;
                const float pixelU = pixels.u[source];
                const float pixelV = pixels.v[source];
                isInUnit = isInUnit && pixelU >= 0.0f && pixelU <= 1.0f && pixelV >= 0.0f && pixelV <= 1.0f;
                Array<float> color(m_data->componentCount, 0.0f, 4);
                m_mesh->getColor(item, pixelU, pixelV, color.getData());
                isGuarded = isGuarded && color.isGuarded();
                std::copy_n(color.getData(), m_data->componentCount, m_colors.begin() + qsizetype(target * m_data->componentCount));
            }
        }
    }

    double getAlpha(int x, int y) const { return double(m_alphas[getIndex(x, y)]); }
    double getColor(int x, int y, size_t component = 0) const { return double(m_colors[getIndex(x, y) * m_data->componentCount + component]); }

    /// Is it the color up to the rounding of the weights?
    bool hasColor(int x, int y, double value) const { return std::abs(getColor(x, y) - value) < 1.0e-6; }
    size_t getPaintedCount() const { return size_t(std::count_if(m_alphas.cbegin(), m_alphas.cend(), [](float alpha) { return alpha > 0.0f; })); }

    /// The number of the pixels of the area that are not whole
    int getHoleCount(const QRect& area) const
    {
        int count = 0;
        for (int y = area.top(); y <= area.bottom(); ++y)
        {
            for (int x = area.left(); x <= area.right(); ++x)
            {
                count += getAlpha(x, y) == 1.0 ? 0 : 1;
            }
        }
        return count;
    }

    const PDFRasterShadingMesh& getMesh() const { return *m_mesh; }

    bool isGuarded = true;      ///< Nothing is written out of the arrays
    bool isInUnit = true;       ///< All the parameters are numbers from 0 to 1
    qint64 markCount = 0;       ///< Marked pixels

private:
    /// Numbers with a guard on both sides
    template<typename Number>
    class Array
    {
    public:
        explicit Array(size_t count, Number value, size_t guardSize = 4096) :
            m_values(count + 2 * guardSize, value),
            m_guardSize(guardSize)
        {
            for (size_t i = 0; i < guardSize; ++i)
            {
                m_values[i] = getGuard(i);
                m_values[guardSize + count + i] = getGuard(i);
            }
        }

        Number* getData() { return m_values.data() + m_guardSize; }
        bool isGuarded() const
        {
            const size_t end = m_values.size() - m_guardSize;
            bool isEqual = true;
            for (size_t i = 0; i < m_guardSize; ++i)
            {
                isEqual = isEqual && m_values[i] == getGuard(i) && m_values[end + i] == getGuard(i);
            }
            return isEqual;
        }

    private:
        /// As an item, -5 is one that only touches the pixel, and as the count of a row, 0 is a finished one: both would be changed
        static constexpr Number getGuard(size_t index) { return index % 3 == 1 ? Number(0) : Number(-5); }

        std::vector<Number> m_values;
        size_t m_guardSize;
    };

    size_t getIndex(int x, int y) const { return size_t(y) * size_t(m_page.width()) + size_t(x); }

    Settings m_settings;
    std::shared_ptr<const PDFShadingMeshData> m_data;
    QRect m_page;
    std::unique_ptr<PDFRasterShadingMesh> m_mesh;
    std::vector<float> m_alphas;
    std::vector<float> m_colors;
};

class RasterShadingMeshTest : public QObject
{
    Q_OBJECT

private slots:
    // Pictures
    void exactSides_data();
    void exactSides();
    void centersOnEdges_data();
    void centersOnEdges();
    void edgeThroughCenters();
    void vertexInCenter();
    void horizontalEdgeColors();
    void smallCells();
    void layersInTouchedPixels();
    void gapUnderSample();
    void thinTriangles();
    void folds_data();
    void folds();
    void crossedSides_data();
    void crossedSides();
    void slightlyBentSides_data();
    void slightlyBentSides();

    // Arrays
    void areas_data();
    void areas();
    void farVertices();
    void components_data();
    void components();

    // Limits
    void flatPatches();
    void countOfCells();
    void divisionInBothDirections();
    void manyTriangles();
    void separateTriangles();
    void budgetOfPatches();
    void workOfSmallItems();

    // Cancellation
    void canceledPreparation_data();
    void canceledPreparation();
    void canceledDrawing_data();
    void canceledDrawing();

private:
    using Data = RasterShadingMeshTestData;
    using Image = RasterShadingMeshTestImage;
    using State = PDFRasterShadingMesh::State;

    static constexpr int SIZE = 200;

    /// The value of a cubic Bezier curve
    static double bernstein(const std::array<double, 4>& values, double t)
    {
        const double s = 1.0 - t;
        return values[0] * s * s * s + values[1] * 3.0 * t * s * s + values[2] * 3.0 * t * t * s + values[3] * t * t * t;
    }

    /// The control points of a square with the given side, without any bend
    static QPointF getSquarePoint(const QPointF& corner, double side, int column, int row) { return corner + QPointF(side * column / 3.0, side * row / 3.0); }

    /// The distance of the point inside of a convex polygon from its nearest side, negative outside of it
    static double getInnerDistance(const std::vector<QPointF>& polygon, const QPointF& point)
    {
        const auto getSide = [](const QPointF& a, const QPointF& b, const QPointF& p) { return ((b.x() - a.x()) * (p.y() - a.y()) - (b.y() - a.y()) * (p.x() - a.x())) / std::hypot(b.x() - a.x(), b.y() - a.y()); };
        const double orientation = getSide(polygon[0], polygon[1], polygon[2]) > 0.0 ? 1.0 : -1.0;
        double distance = std::numeric_limits<double>::infinity();
        for (size_t i = 0; i < polygon.size(); ++i)
        {
            distance = std::min(distance, orientation * getSide(polygon[i], polygon[(i + 1) % polygon.size()], point));
        }
        return distance;
    }

    /// The state of a mesh with a limit of the cells for the whole page
    static State getLimitedState(const Data& data, qint64 cellCount)
    {
        Image::Settings settings;
        settings.limits.cellCount = cellCount;
        settings.limits.pixelsOfCell = std::numeric_limits<int>::max();
        return Image(data, settings).getMesh().getState();
    }

    /// Random patches, much larger than the page and folded
    static Data getLargePatches()
    {
        std::mt19937 random(6);
        Data data(true);
        for (int i = 0; i < 300; ++i)
        {
            data.addPatch([&random](int, int) { const double x = -500.0 + random() % 1200; return QPointF(x, -500.0 + random() % 1200); });
        }
        return data;
    }
};

// ---------------------------------------------------------------------------------------------------------------------
//  Pictures
// ---------------------------------------------------------------------------------------------------------------------

void RasterShadingMeshTest::exactSides_data()
{
    // The part of the first and of the last pixel under a rectangle in 1/64
    QTest::addColumn<int>("part");
    for (const int part : { 0, 1, 2, 3, 13, 32, 61, 62, 63 })
    {
        QTest::addRow("%d / 64", part) << part;
    }
}

void RasterShadingMeshTest::exactSides()
{
    // The 64 samples are in the middle of 64 columns and of 64 rows of the pixel, so the shape at a side parallel to the axes is exact in 1/64
    QFETCH(int, part);
    const double shift = part / 64.0;
    const QRectF rect(QPointF(21.0 - shift, 31.0 - shift), QPointF(150.0 + shift, 140.0 + shift));
    Data triangles(false);
    triangles.addRectangle(rect, 0.5f);
    Data patch(true);
    patch.addPatch([&rect](int column, int row) { return rect.topLeft() + QPointF(rect.width() * column / 3.0, rect.height() * row / 3.0); });
    for (const Data* data : { &triangles, &patch })
    {
        Image image(*data);
        image.draw();
        QVERIFY(image.isGuarded && image.isInUnit);
        QCOMPARE(image.getHoleCount(QRect(QPoint(21, 31), QPoint(149, 139))), 0);
        for (int x = 25; x < 145; ++x)
        {
            QCOMPARE(image.getAlpha(x, 30), shift);
            QCOMPARE(image.getAlpha(x, 140), shift);
            QCOMPARE(image.getAlpha(x, 29), 0.0);
            QCOMPARE(image.getAlpha(x, 141), 0.0);
        }
        for (int y = 35; y < 135; ++y)
        {
            QCOMPARE(image.getAlpha(20, y), shift);
            QCOMPARE(image.getAlpha(150, y), shift);
            QCOMPARE(image.getAlpha(19, y), 0.0);
            QCOMPARE(image.getAlpha(151, y), 0.0);
        }
    }
}

void RasterShadingMeshTest::centersOnEdges_data()
{
    // The direction of the columns and of the rows of the lattice, and its cells
    QTest::addColumn<QPointF>("column");
    QTest::addColumn<QPointF>("row");
    QTest::addColumn<int>("count");
    for (const int count : { 19, 7 })
    {
        const double size = 133.0 / count;
        QTest::addRow("%d cells", count) << QPointF(size, 0) << QPointF(0, size) << count;
        QTest::addRow("%d cells, back", count) << QPointF(-size, 0) << QPointF(0, -size) << count;
        QTest::addRow("%d cells, columns back", count) << QPointF(-size, 0) << QPointF(0, size) << count;
        QTest::addRow("%d cells, rows back", count) << QPointF(size, 0) << QPointF(0, -size) << count;
    }

    QTest::newRow("turned") << QPointF(2.1, 0.7) << QPointF(-0.7, 2.1) << 57;
}

void RasterShadingMeshTest::centersOnEdges()
{
    // A center on the common edge belongs to just one of both triangles, so no pixel inside of the lattice is transparent
    QFETCH(QPointF, column);
    QFETCH(QPointF, row);
    QFETCH(int, count);
    const QPointF origin(column.x() < 0.0 ? 153.5 : column.y() != 0.0 ? 60.5 : 20.5, row.y() < 0.0 ? 153.5 : column.y() != 0.0 ? 30.5 : 20.5);
    Data data(false);
    data.addLattice(count, count, [&](int x, int y) { return origin + x * column + y * row; });
    Image image(data);
    image.draw();
    QVERIFY(image.isGuarded && image.isInUnit);
    const std::vector<QPointF> outline = { origin, origin + count * column, origin + count * (column + row), origin + count * row };
    int pixelCount = 0;
    for (int y = 0; y < SIZE; ++y)
    {
        for (int x = 0; x < SIZE; ++x)
        {
            // The whole pixel is inside
            const bool isInside = getInnerDistance(outline, QPointF(x + 0.5, y + 0.5)) > 0.75;
            pixelCount += isInside ? 1 : 0;
            QVERIFY2(!isInside || image.getAlpha(x, y) == 1.0, qPrintable(QString("(%1, %2): %3").arg(x).arg(y).arg(image.getAlpha(x, y))));
        }
    }
    QVERIFY(pixelCount > 2000);
}

void RasterShadingMeshTest::edgeThroughCenters()
{
    // The edges go through centers of pixels, but only up to the rounding of their ends, so both triangles have to compute the same number. These edges were found by a search.
    const std::vector<std::array<QPointF, 2>> edges = { { QPointF(60.1, 58.9), QPointF(107.3, 70.7) }, { QPointF(24.0, 27.3), QPointF(118.5, 102.9) }, { QPointF(65.3, 59.7), QPointF(89.9, 158.1) },
                                                        { QPointF(72.6, 68.9), QPointF(139.8, 113.7) }, { QPointF(91.9, 30.7), QPointF(123.4, 72.7) }, { QPointF(73.1, 92.4), QPointF(125.3, 170.7) } };
    for (const auto& [first, last] : edges)
    {
        // Wide triangles, and those with a few pixels in a row
        for (const double size : { 0.5, 0.06 })
        {
            const QPointF normal = size * QPointF(first.y() - last.y(), last.x() - first.x());
            const QPointF middle = 0.5 * (first + last);
            Data data(false);
            data.addTriangle({ first, last, middle + normal }, 0.5f);
            data.addTriangle({ last, first, middle - normal }, 0.5f);
            Image image(data);
            image.draw();
            const std::vector<QPointF> outline = { first, middle - normal, last, middle + normal };
            for (int y = 0; y < SIZE; ++y)
            {
                for (int x = 0; x < SIZE; ++x)
                {
                    const bool isInside = getInnerDistance(outline, QPointF(x + 0.5, y + 0.5)) > 0.75;
                    QVERIFY2(!isInside || image.getAlpha(x, y) == 1.0, qPrintable(QString("(%1, %2), edge from (%3, %4)").arg(x).arg(y).arg(first.x()).arg(first.y())));
                }
            }
        }
    }
}

void RasterShadingMeshTest::vertexInCenter()
{
    // A fan of triangles around a vertex in the center of a pixel. The crossings of its inner edges with the row are at this center only up to the rounding, and the triangles that are
    // narrow in the tile are tested pixel by pixel, so both ways have to decide in the same way. A difference is rare, these fans were found by a search.
    using Fan = std::vector<QPointF>;
    const std::vector<Fan> fans = { { QPointF(5.5, 81.5), QPointF(333.63, 81.5), QPointF(-154.0, 431.0), QPointF(-212.5, 78.9), QPointF(127.305, -230.855) },
                                    { QPointF(0.5, 95.5), QPointF(223.43, 95.5), QPointF(-131.662, 393.837), QPointF(-359.05, 70.23), QPointF(25.2, -286.3) },
                                    { QPointF(3.5, 74.5), QPointF(240.7, 74.5), QPointF(-59.947, 428.38), QPointF(-233.5, 68.3), QPointF(17.4, -270.4) },
                                    { QPointF(1.5, 112.5), QPointF(260.426, 112.5), QPointF(-33.5, 331.3), QPointF(-246.242, 27.056), QPointF(32.68, -158.83) } };
    for (const Fan& fan : fans)
    {
        Data data(false);
        for (size_t i = 1; i < fan.size(); ++i)
        {
            data.addTriangle({ fan[0], fan[i], fan[i + 1 < fan.size() ? i + 1 : 1] }, 0.5f);
        }
        Image image(data);
        image.draw();
        QVERIFY2(image.getHoleCount(QRect(0, 64, 64, 64)) == 0, qPrintable(QString("center (%1, %2)").arg(fan[0].x()).arg(fan[0].y())));
    }
}

void RasterShadingMeshTest::horizontalEdgeColors()
{
    // Two triangles with a common horizontal edge near the center of the row 60. The row belongs to one of them, whichever vertex is the first and whichever triangle is above.
    for (const double height : { 60.7, 60.3 })
    {
        for (qsizetype first = 0; first < 3; ++first)
        {
            for (const bool isUpperLast : { false, true })
            {
                std::array<QPointF, 3> upper = { QPointF(20, height), QPointF(180, height), QPointF(100, 20) };
                std::array<QPointF, 3> lower = { QPointF(180, height), QPointF(20, height), QPointF(100, 110) };
                std::rotate(upper.begin(), upper.begin() + first, upper.end());
                std::rotate(lower.begin(), lower.begin() + first, lower.end());
                Data data(false);
                data.addTriangle(isUpperLast ? lower : upper, isUpperLast ? 0.0f : 1.0f);
                data.addTriangle(isUpperLast ? upper : lower, isUpperLast ? 1.0f : 0.0f);
                Image image(data);
                image.draw();
                for (int x = 30; x < 170; ++x)
                {
                    QVERIFY(image.hasColor(x, 59, 1.0));
                    QVERIFY(image.hasColor(x, 60, height > 60.5 ? 1.0 : 0.0));
                    QVERIFY(image.hasColor(x, 61, 0.0));
                    QCOMPARE(image.getAlpha(x, 60), 1.0);
                }
            }
        }
    }
}

void RasterShadingMeshTest::smallCells()
{
    // Cells of one pixel: twice the area of their triangles is 1
    for (const double shift : { 0.0, 0.25, 0.5 })
    {
        Data data(false);
        data.addLattice(40, 30, [shift](int column, int row) { return QPointF(20.0 + shift + column, 30.0 + shift + row); });
        Image image(data);
        image.draw();
        QCOMPARE(image.getHoleCount(QRect(21, 31, 38, 28)), 0);
        QCOMPARE(image.getAlpha(19, 40), 0.0);
        QCOMPARE(image.getAlpha(20, 40), 1.0 - shift);
        QCOMPARE(image.getAlpha(60, 40), shift);
    }
}

void RasterShadingMeshTest::layersInTouchedPixels()
{
    // The column 20 is only touched by all the layers, the last one is above (8.7.4.5.5)
    Data data(false);
    data.addRectangle(QRectF(20.625, 30, 60, 100), 0.25f);
    data.addRectangle(QRectF(20.75, 30, 60, 100), 0.5f);
    data.addRectangle(QRectF(20.6875, 30, 60, 60), 0.75f);
    Image image(data);
    image.draw();
    for (int y = 32; y < 128; ++y)
    {
        const double expected = y < 90 ? 0.75 : 0.5;
        QVERIFY(image.hasColor(20, y, expected));
        QVERIFY(image.hasColor(21, y, expected));
        QCOMPARE(image.getAlpha(20, y), 0.375);
    }
}

void RasterShadingMeshTest::gapUnderSample()
{
    // Both upper rectangles touch all samples of the column 100, but its center is in the gap between them: the color is that of the lower rectangle
    Data data(false);
    data.addRectangle(QRectF(20, 20, 160, 160), 0.25f);
    data.addRectangle(QRectF(QPointF(30, 30), QPointF(100.495, 170)), 0.75f);
    data.addRectangle(QRectF(QPointF(100.505, 30), QPointF(170, 170)), 0.75f);
    Image image(data);
    image.draw();
    QCOMPARE(image.getHoleCount(QRect(21, 21, 158, 158)), 0);
    for (int y = 32; y < 168; ++y)
    {
        QVERIFY(image.hasColor(99, y, 0.75));
        QVERIFY(image.hasColor(100, y, 0.25));
        QVERIFY(image.hasColor(101, y, 0.75));
    }
}

void RasterShadingMeshTest::thinTriangles()
{
    // The center of a pixel is on the longest side of triangles with nearly no area, so the weights of the vertices come from a division by nearly zero. They stay between 0 and 1.
    std::mt19937 random(3);
    Data data(false);
    for (int i = 0; i < 3000; ++i)
    {
        const double halfWidth = 1 + int(random() % 9);
        const double halfHeight = int(random() % 9);
        const double x = 3.5 + random() % 180;
        const double y = 3.5 + random() % 180;
        const double height = std::pow(10.0, -11.0 - double(random() % 5)) * (i % 2 == 0 ? 1.0 : -1.0);
        data.addTriangle({ QPointF(x, y), QPointF(x + 2.0 * halfWidth, y + 2.0 * halfHeight), QPointF(x + halfWidth + height, y + halfHeight - height) }, 0.5f);
    }
    Image image(data);
    image.draw();
    QVERIFY(image.getPaintedCount() > 0);
    QVERIFY(image.isInUnit && image.isGuarded);
}

void RasterShadingMeshTest::folds_data()
{
    // The coordinate that goes there and back, and the way of the other one
    QTest::addColumn<QList<double>>("fold");
    QTest::addColumn<bool>("isSkew");
    const std::vector<QList<double>> folds = { { 25.0, 285.0, -75.0, 165.0 }, { 25.0, 325.0, -135.0, 125.0 }, { 25.0, 245.0, 45.0, 25.0 }, { 55.0, 355.0, -225.0, 85.0 } };
    for (size_t i = 0; i < folds.size(); ++i)
    {
        QTest::addRow("fold %d", int(i)) << folds[i] << false;
        QTest::addRow("fold %d, skew", int(i)) << folds[i] << true;
    }
}

void RasterShadingMeshTest::folds()
{
    // One coordinate of the patch depends only on one parameter, so its shape ends at the least and at the largest value of a cubic polynomial. A fold is a smooth edge as any
    // other one. The triangles are at most 1/8 of a pixel from the surface, so the shape is so precise too.
    QFETCH(QList<double>, fold);
    QFETCH(bool, isSkew);
    const std::array<double, 4> values = { fold[0], fold[1], fold[2], fold[3] };
    double minimum = values[0];
    double maximum = values[0];
    for (int i = 0; i <= 20000; ++i)
    {
        minimum = std::min(minimum, bernstein(values, i / 20000.0));
        maximum = std::max(maximum, bernstein(values, i / 20000.0));
    }
    const std::array<double, 4> ways = { 0.0, isSkew ? 20.0 : 50.0, isSkew ? 120.0 : 100.0, 150.0 };
    const double slope = isSkew ? 0.17 : 0.0;
    for (const bool isAlongV : { false, true })
    {
        for (const bool isMirrored : { false, true })
        {
            Data data(true);
            data.addPatch([&](int column, int row)
            {
                const int foldedIndex = isAlongV ? row : column;
                const int straightIndex = isAlongV ? column : row;
                const double position = values[size_t(isMirrored ? 3 - foldedIndex : foldedIndex)];
                const double way = 25.0 + ways[size_t(isMirrored ? 3 - straightIndex : straightIndex)] + slope * (position - 25.0);
                return isAlongV ? QPointF(way, position) : QPointF(position, way);
            });
            Image image(data);
            image.draw();
            QVERIFY(image.isGuarded && image.isInUnit);
            for (int position = 0; position < SIZE; ++position)
            {
                const double expected = std::clamp(std::min(position + 1.0, maximum) - std::max(double(position), minimum), 0.0, 1.0);
                for (int way = 60; way < 170; ++way)
                {
                    const double alpha = isAlongV ? image.getAlpha(way, position) : image.getAlpha(position, way);
                    QVERIFY2(std::abs(alpha - expected) < 0.14, qPrintable(QString("along v %1, mirrored %2, position %3, way %4: %5, expected %6").arg(isAlongV).arg(isMirrored).arg(position).arg(way).arg(alpha).arg(expected)));
                }
            }
        }
    }
}

void RasterShadingMeshTest::crossedSides_data()
{
    QTest::addColumn<double>("size");
    QTest::addColumn<int>("order");
    for (const double size : { 60.0, 180.0 })
    {
        for (int order = 0; order < 8; ++order)
        {
            QTest::addRow("size %.0f, order %d", size, order) << size << order;
        }
    }
}

void RasterShadingMeshTest::crossedSides()
{
    // A bilinear patch whose two sides cross each other: it is folded along a curve that touches all four sides, and this curve is a part of its outline
    QFETCH(double, size);
    QFETCH(int, order);
    const QPointF origin(10.2 + 0.31 * order, 12.4 + 0.17 * order);
    const std::array<QPointF, 4> corners = { origin, origin + QPointF(size, size), origin + QPointF(size, 0.1 * size), origin + QPointF(0.05 * size, size) };
    Data data(true);
    data.addPatch([&](int column, int row)
    {
        // The same surface with other directions of the parameters
        if (order & 1)
        {
            column = 3 - column;
            row = 3 - row;
        }
        if (order & 2)
        {
            std::swap(column, row);
        }
        if (order & 4)
        {
            column = 3 - column;
        }
        const double s = column / 3.0;
        const double t = row / 3.0;
        return (1.0 - s) * ((1.0 - t) * corners[0] + t * corners[1]) + s * ((1.0 - t) * corners[2] + t * corners[3]);
    });
    Image image(data);
    image.draw();
    QVERIFY(image.isGuarded && image.isInUnit);

    // S = corner0 + s a + t b + s t c. A point is covered, if it has some s and t between 0 and 1: (P - corner0 - t b) x (a + t c) = 0 is quadratic in t.
    const QPointF a = corners[2] - corners[0];
    const QPointF b = corners[1] - corners[0];
    const QPointF c = corners[0] - corners[1] - corners[2] + corners[3];
    const auto cross = [](const QPointF& first, const QPointF& second) { return first.x() * second.y() - first.y() * second.x(); };
    const auto isCovered = [&](const QPointF& position)
    {
        const QPointF point = position - corners[0];
        const double constant = cross(point, a);
        const double linear = cross(point, c) - cross(b, a);
        const double square = -cross(b, c);
        const double discriminant = linear * linear - 4.0 * square * constant;
        for (const double sign : { -1.0, 1.0 })
        {
            const double t = discriminant >= 0.0 ? (-linear + sign * std::sqrt(discriminant)) / (2.0 * square) : -1.0;
            const QPointF direction = a + t * c;
            const double s = QPointF::dotProduct(point - t * b, direction) / QPointF::dotProduct(direction, direction);
            if (t >= 0.0 && t <= 1.0 && s >= 0.0 && s <= 1.0)
            {
                return true;
            }
        }
        return false;
    };
    for (int y = 0; y < SIZE; ++y)
    {
        for (int x = 0; x < SIZE; ++x)
        {
            constexpr int COUNT = 16;
            int count = 0;
            for (int i = 0; i < COUNT * COUNT; ++i)
            {
                count += isCovered(QPointF(x + (i % COUNT + 0.5) / COUNT, y + (i / COUNT + 0.5) / COUNT)) ? 1 : 0;
            }
            const double expected = double(count) / (COUNT * COUNT);
            QVERIFY2(std::abs(image.getAlpha(x, y) - expected) < 0.17, qPrintable(QString("(%1, %2): %3, expected %4").arg(x).arg(y).arg(image.getAlpha(x, y)).arg(expected)));
        }
    }
}

void RasterShadingMeshTest::slightlyBentSides_data()
{
    QTest::addColumn<int>("side");
    QTest::newRow("v = 0") << 0;
    QTest::newRow("v = 1") << 1;
    QTest::newRow("u = 0") << 2;
    QTest::newRow("u = 1") << 3;
}

void RasterShadingMeshTest::slightlyBentSides()
{
    // One side of a square is bent out by up to 0.75 * bend in its middle, so only this side can be divided. The opposite one stays a line, or it is bent in the same direction a bit
    // less: the surface is nearly flat then, but one of the sides needs a division.
    QFETCH(int, side);
    const bool isAlongU = side < 2;
    const bool isEnd = side % 2 != 0;
    for (int i = 0; i < 80; ++i)
    {
        const double bend = 0.0125 * (i / 2 + 1);
        const double oppositeBend = i % 2 != 0 ? bend - 0.0125 : 0.0;
        Data data(true);
        data.addPatch([&](int column, int row)
        {
            const int across = isAlongU ? row : column;
            const double sideBend = across == (isEnd ? 3 : 0) ? bend : across == (isEnd ? 0 : 3) ? oppositeBend : 0.5 * (bend + oppositeBend);
            const double shift = (isAlongU ? column : row) % 3 != 0 ? (isEnd ? sideBend : -sideBend) : 0.0;
            return getSquarePoint(QPointF(30, 28), 135.0, column, row) + (isAlongU ? QPointF(0, shift) : QPointF(shift, 0));
        });
        Image image(data);
        image.draw();
        QCOMPARE(image.getHoleCount(QRect(31, 29, 133, 133)), 0);
        for (int j = 2; j < 133; ++j)
        {
            // The curve is 3 b t (1 - t) out of the line; the error of the curve is under 1/32 of a pixel, that of the samples under 1/64
            const double t = (j + 0.5) / 135.0;
            const double expected = 3.0 * bend * t * (1.0 - t);
            const double alpha = isAlongU ? image.getAlpha(30 + j, isEnd ? 163 : 27) : image.getAlpha(isEnd ? 165 : 29, 28 + j);
            QVERIFY2(std::abs(alpha - expected) < 3.0 / 64.0, qPrintable(QString("bend %1, pixel %2: %3, expected %4").arg(bend).arg(j).arg(alpha).arg(expected)));
        }
    }
}

// ---------------------------------------------------------------------------------------------------------------------
//  Arrays
// ---------------------------------------------------------------------------------------------------------------------

void RasterShadingMeshTest::areas_data()
{
    // The page, a mesh, and an area that is not a tile
    QTest::addColumn<QSize>("size");
    QTest::addColumn<QRect>("mesh");
    QTest::addColumn<QRect>("area");
    QTest::newRow("tiles") << QSize(200, 200) << QRect(0, 0, 200, 200) << QRect(64, 64, 64, 64);
    QTest::newRow("one row") << QSize(64, 1) << QRect(2, -1, 58, 4) << QRect(0, 0, 64, 1);
    QTest::newRow("one row in the last tile") << QSize(64, 129) << QRect(0, 120, 64, 20) << QRect(0, 128, 64, 1);
    QTest::newRow("part of the mesh") << QSize(200, 200) << QRect(90, 90, 60, 60) << QRect(64, 60, 50, 60);
    QTest::newRow("before the mesh") << QSize(200, 200) << QRect(140, 140, 40, 40) << QRect(0, 0, 60, 60);
    QTest::newRow("beside the mesh") << QSize(200, 200) << QRect(140, 10, 40, 40) << QRect(0, 140, 60, 60);
    QTest::newRow("behind the mesh") << QSize(200, 200) << QRect(10, 10, 40, 40) << QRect(144, 150, 50, 50);
    QTest::newRow("first column") << QSize(200, 200) << QRect(0, 20, 1, 100) << QRect(0, 0, 64, 64);
    QTest::newRow("corner of the page") << QSize(200, 200) << QRect(199, 199, 30, 30) << QRect(192, 192, 8, 8);
}

void RasterShadingMeshTest::areas()
{
    // Rectangles in whole pixels have no smooth side: the pixels are those of the rectangle, everything else is untouched, also the memory around the arrays
    QFETCH(QSize, size);
    QFETCH(QRect, mesh);
    QFETCH(QRect, area);
    Image::Settings settings;
    settings.size = size;
    const QRect visible = mesh.intersected(QRect(QPoint(0, 0), size));
    for (const bool isPatch : { false, true })
    {
        Data data(isPatch);
        if (isPatch)
        {
            data.addPatch([&mesh](int column, int row) { return QPointF(mesh.topLeft()) + QPointF(mesh.width() * column / 3.0, mesh.height() * row / 3.0); });
        }
        else
        {
            // Two layers, so the lower one finds finished rows
            data.addRectangle(QRectF(mesh), 0.25f);
            data.addRectangle(QRectF(mesh), 0.75f);
        }
        Image whole(data, settings);
        whole.draw();
        QVERIFY(whole.getMesh().getBounds().contains(visible));
        QVERIFY(whole.isGuarded && whole.isInUnit);
        QCOMPARE(whole.getPaintedCount(), size_t(visible.width()) * size_t(visible.height()));
        QCOMPARE(whole.getHoleCount(visible), 0);
        QVERIFY(isPatch || whole.hasColor(visible.center().x(), visible.center().y(), 0.75));

        Image part(data, settings);
        part.draw(area);
        const QRect visiblePart = visible.intersected(area);
        QVERIFY(part.isGuarded && part.isInUnit);
        QCOMPARE(part.getPaintedCount(), visiblePart.isEmpty() ? size_t(0) : size_t(visiblePart.width()) * size_t(visiblePart.height()));
        QCOMPARE(part.getHoleCount(visiblePart), 0);
    }

    // Everything out of the page
    Data data(false);
    data.addRectangle(QRectF(300, 300, 50, 50), 0.5f);
    Image image(data, settings);
    image.draw();
    QVERIFY(image.getMesh().getBounds().isEmpty() && image.isGuarded);
    QCOMPARE(image.getPaintedCount(), size_t(0));
}

void RasterShadingMeshTest::farVertices()
{
    // The vertices are out of the range of an integer, the sides are smooth and go over the page
    const std::vector<std::array<QPointF, 3>> triangles = { { QPointF(100.3, 50.2), QPointF(1.0e10, 80), QPointF(1.0e10, 3.0e9) }, { QPointF(-2.0e11, 20), QPointF(90, 150.4), QPointF(-1.0e10, 1.0e11) },
                                                            { QPointF(1.0e10, 10), QPointF(3.0e10, 200), QPointF(2.0e10, 900) }, { QPointF(-1.0e10, 100), QPointF(3.0e10, 101), QPointF(1.0e10, 103.5) },
                                                            { QPointF(-1.0e10, -1.0e10), QPointF(3.0e10, -1.0e10), QPointF(-1.0e10, 3.0e10) },
                                                            { QPointF(10, 20), QPointF(1.0e11, 20), QPointF(1.0e11, 190) }, { QPointF(140, 20), QPointF(-1.0e11, 20), QPointF(-1.0e11, 190) } };
    for (const std::array<QPointF, 3>& triangle : triangles)
    {
        // Another triangle is over the page, its sides are in all rows
        Data data(false);
        data.addTriangle({ QPointF(150.5, -10), QPointF(151.5, 210), QPointF(150.5, 210) }, 0.25f);
        data.addTriangle(triangle, 0.5f);
        Image image(data);
        image.draw();
        QVERIFY(image.isGuarded && image.isInUnit);
        const std::vector<QPointF> outline(triangle.cbegin(), triangle.cend());
        for (int y = 0; y < SIZE; ++y)
        {
            for (int x = 0; x < 150; ++x)
            {
                // Whole inside, touched, or whole outside
                const double distance = getInnerDistance(outline, QPointF(x + 0.5, y + 0.5));
                const bool isRight = distance > 0.75 ? image.getAlpha(x, y) == 1.0 : distance > -0.75 || image.getAlpha(x, y) == 0.0;
                QVERIFY2(isRight, qPrintable(QString("(%1, %2): %3, distance %4").arg(x).arg(y).arg(image.getAlpha(x, y)).arg(distance)));
            }
        }
    }
}

void RasterShadingMeshTest::components_data()
{
    QTest::addColumn<int>("count");
    QTest::newRow("1") << 1;
    QTest::newRow("4") << 4;
}

void RasterShadingMeshTest::components()
{
    // The colors for each number of the components, and nothing behind them
    QFETCH(int, count);
    const auto getColor = [count](double base)
    {
        Data::Color color;
        for (int i = 0; i < count; ++i)
        {
            color.push_back(float(base + 0.01 * i));
        }
        return color;
    };
    Data triangles(false, size_t(count));
    triangles.addTriangle({ QPointF(20, 20), QPointF(170, 20), QPointF(20, 170) }, { getColor(0.1), getColor(0.3), getColor(0.5) });
    Data patch(true, size_t(count));
    patch.addPatch([](int column, int row) { return getSquarePoint(QPointF(20, 20), 101.0, column, row); });
    for (const bool isPatch : { false, true })
    {
        Image image(isPatch ? patch : triangles);
        image.draw();
        QVERIFY(image.isGuarded && image.isInUnit);
        for (int i = 0; i < count; ++i)
        {
            // The middle of the patch is (70.5, 70.5), that of the triangle is (70, 70), and its color grows by 0.2 / 150 and by 0.4 / 150 for one pixel
            const double expected = isPatch ? 0.375 : 0.3 + 0.01 * i + 0.5 * 0.6 / 150.0;
            QVERIFY2(std::abs(image.getColor(70, 70, size_t(i)) - expected) < 1.0e-5, qPrintable(QString("%1: %2, expected %3").arg(i).arg(image.getColor(70, 70, size_t(i))).arg(expected)));
        }
    }
}

// ---------------------------------------------------------------------------------------------------------------------
//  Limits
// ---------------------------------------------------------------------------------------------------------------------

void RasterShadingMeshTest::flatPatches()
{
    // An affine image of the unit square is its own grid of one cell, so a mesh of them has as many cells as patches. The limit is exact.
    const std::vector<std::array<QPointF, 3>> images = { { QPointF(20, 20), QPointF(96, 0), QPointF(0, 96) }, { QPointF(20, 30), QPointF(96, 24), QPointF(12, 96) }, { QPointF(120, 40), QPointF(-48, 72), QPointF(36, 48) } };
    Data all(true);
    for (const auto& [origin, first, second] : images)
    {
        const auto getPoint = [&origin, &first, &second](int column, int row) { return origin + first * (column / 3.0) + second * (row / 3.0); };
        Data data(true);
        data.addPatch(getPoint);
        all.addPatch(getPoint);
        QCOMPARE(int(getLimitedState(data, 1)), int(State::Complete));
    }
    QCOMPARE(int(getLimitedState(all, 3)), int(State::Complete));
    QCOMPARE(int(getLimitedState(all, 2)), int(State::Simplified));
}

void RasterShadingMeshTest::countOfCells()
{
    // Four times larger second derivative needs a half of the size of the cells, so the number of the cells doubles. The way to the cells of a large patch is counted too, but it is
    // short: a block of 64 cells is one step.
    const auto getCellCount = [](double bend)
    {
        Data data(true);
        data.addPatch([bend](int column, int row) { return getSquarePoint(QPointF(20, 60), 90.0, column, row) + QPointF(0, column % 3 == 0 ? 0.0 : bend); });
        qint64 count = 1;
        while (getLimitedState(data, count) != State::Complete)
        {
            ++count;
        }
        return count;
    };
    const qint64 smallCount = getCellCount(1.0);
    QVERIFY(smallCount > 1 && smallCount <= 8 && std::has_single_bit(quint64(smallCount)));
    qint64 expected = smallCount;
    for (const double bend : { 4.0, 16.0, 64.0 })
    {
        expected *= 2;
        const qint64 count = getCellCount(bend);
        QVERIFY2(count >= expected && count <= expected + expected / 4, qPrintable(QString("%1: %2, cells %3").arg(bend).arg(count).arg(expected)));
    }
}

void RasterShadingMeshTest::divisionInBothDirections()
{
    // Patches over the limit are divided less in both directions, so those curved along v have as little work as the same ones turned along u
    const auto getWork = [](bool isAlongV, qint64 cellCount)
    {
        Data data(true);
        for (int i = 0; i < 100; ++i)
        {
            data.addPatch([isAlongV](int column, int row)
            {
                const int along = isAlongV ? row : column;
                const QPointF point(30.0 + 30.0 * along, 30.0 + 30.0 * (isAlongV ? column : row) + (along % 3 == 0 ? 0.0 : 40.0));
                return isAlongV ? QPointF(point.y(), point.x()) : point;
            });
        }
        Image::Settings settings;
        settings.limits.cellCount = cellCount;
        settings.limits.pixelsOfCell = std::numeric_limits<int>::max();
        const Image image(data, settings);
        return std::pair(image.getMesh().getState(), image.getMesh().getWork(QRect(0, 0, SIZE, SIZE)));
    };
    const auto [stateU, workU] = getWork(false, 400);
    const auto [stateV, workV] = getWork(true, 400);
    const auto [completeState, completeWork] = getWork(true, 1000000);
    QVERIFY(stateU == State::Simplified && stateV == State::Simplified && completeState == State::Complete);
    QCOMPARE(workV, workU);
    QVERIFY(workU > 0 && completeWork > workV);
}

void RasterShadingMeshTest::manyTriangles()
{
    // The default limit is 2^21 vertices, so the budget of a page has to suffice for a lattice with 300 thousand of them and with 600 thousand triangles
    Data data(false);
    data.addLattice(559, 559, [](int column, int row) { return QPointF(0.35 * column, 0.35 * row); });
    QCOMPARE(int(Image(data).getMesh().getState()), int(State::Complete));
}

void RasterShadingMeshTest::separateTriangles()
{
    // Triangles without a common edge: each of their edges has its own place in a hash table. A search that leaves out some places has no end, and the test is ended by its time.
    std::mt19937 random(9);
    const auto getRandom = [&random](double minimum, double maximum) { return minimum + (maximum - minimum) * double(random() % 1000003) / 1000002.0; };
    for (int i = 0; i < 6000; ++i)
    {
        Data data(false);
        const int count = i % 3 == 0 ? 3 : i % 3 == 1 ? 7 : 6;
        for (int j = 0; j < count; ++j)
        {
            const double x = getRandom(10, 180);
            const double y = getRandom(10, 180);
            const double width = getRandom(1, 9);
            const double height = getRandom(1, 9);
            data.addTriangle({ QPointF(x, y), QPointF(x + width, y + 0.3 * height), QPointF(x + 0.3 * width, y + height) }, 0.5f);
        }
        QVERIFY(Image(data).getMesh().getState() == State::Complete);
    }
}

void RasterShadingMeshTest::budgetOfPatches()
{
    // The search of the cells of patches is taken from the budget again and again, so a mesh with too many of them is refused
    const Data data = getLargePatches();
    Image::Settings settings;
    QVERIFY(Image(data, settings).getMesh().getState() != State::Refused);
    settings.preparationWork = 3000000;
    QCOMPARE(int(Image(data, settings).getMesh().getState()), int(State::Refused));

    // Flat patches as many times have no search, and the same budget suffices
    Data flat(true);
    for (int i = 0; i < 300; ++i)
    {
        flat.addPatch([](int column, int row) { return getSquarePoint(QPointF(20, 20), 90.0, column, row); });
    }
    QCOMPARE(int(Image(flat, settings).getMesh().getState()), int(State::Complete));
}

void RasterShadingMeshTest::workOfSmallItems()
{
    // The work limits the time of a page. That of small items is mostly in the items and in their sides, not in their pixels: a small patch is drawn as two triangles with smooth
    // sides, a triangle inside of a lattice has no smooth side, but its preparation.
    constexpr int COUNT = 100;
    const QRect page(0, 0, SIZE, SIZE);
    Data patches(true);
    Data triangles(false);
    Data lattice(false);
    lattice.addLattice(COUNT, COUNT, [](int column, int row) { return QPointF(20.0 + 0.5 * column, 20.0 + 0.5 * row); });
    for (int i = 0; i < COUNT * COUNT; ++i)
    {
        const QPointF corner(20.0 + 1.5 * (i % COUNT), 20.0 + 1.5 * (i / COUNT));
        patches.addPatch([&corner](int column, int row) { return getSquarePoint(corner, 0.5, column, row); });
        triangles.addRectangle(QRectF(corner, QSizeF(0.5, 0.5)), 0.5f);
    }
    const double patchWork = double(Image(patches).getMesh().getWork(page));
    const double triangleWork = double(Image(triangles).getMesh().getWork(page));
    const double latticeWork = double(Image(lattice).getMesh().getWork(page));
    QVERIFY2(patchWork > triangleWork / 3.0, qPrintable(QString("%1, %2").arg(patchWork).arg(triangleWork)));
    QVERIFY2(latticeWork > triangleWork / 5.0, qPrintable(QString("%1, %2").arg(latticeWork).arg(triangleWork)));
}

// ---------------------------------------------------------------------------------------------------------------------
//  Cancellation
// ---------------------------------------------------------------------------------------------------------------------

void RasterShadingMeshTest::canceledPreparation_data()
{
    // Questions of the whole preparation at least: one for 1024 triangles, or for 1024 edges in each of two passes
    QTest::addColumn<bool>("isPatch");
    QTest::addColumn<int>("count");
    QTest::newRow("triangles") << false << 6 * 60000 / 1024;
    QTest::newRow("patches") << true << 60;
}

void RasterShadingMeshTest::canceledPreparation()
{
    // A canceled preparation ends at once, whichever question is the first one with the answer yes
    QFETCH(bool, isPatch);
    QFETCH(int, count);
    std::mt19937 random(6);
    Data data = isPatch ? getLargePatches() : Data(false);
    for (int i = 0; i < 60000 && !isPatch; ++i)
    {
        const double x = double(random() % 190);
        const double y = double(random() % 190);
        data.addTriangle({ QPointF(x, y), QPointF(x + 5, y), QPointF(x, y + 5) }, 0.5f);
    }
    Image::Settings settings;
    const RasterShadingMeshTestControl unlimited;
    settings.operationControl = &unlimited;
    QVERIFY(Image(data, settings).getMesh().getState() != State::Canceled);
    QVERIFY2(unlimited.getCount() >= count, qPrintable(QString::number(unlimited.getCount())));
    for (int allowedCount = 0; allowedCount < unlimited.getCount(); allowedCount += 1 + unlimited.getCount() / 15)
    {
        const RasterShadingMeshTestControl control(allowedCount);
        settings.operationControl = &control;
        QCOMPARE(int(Image(data, settings).getMesh().getState()), int(State::Canceled));

        // Each level of the calls can ask once more
        QVERIFY2(control.getCount() <= allowedCount + 4, qPrintable(QString("%1 after %2").arg(control.getCount()).arg(allowedCount)));
    }
}

void RasterShadingMeshTest::canceledDrawing_data()
{
    QTest::addColumn<bool>("isPatch");
    QTest::newRow("triangles") << false;
    QTest::newRow("one patch") << true;
}

void RasterShadingMeshTest::canceledDrawing()
{
    // A renderer that is canceled after its last tile. An empty page is enough for it.
    QFETCH(bool, isPatch);
    PDFRasterScene scene;
    scene.groups.resize(1);
    scene.clips.resize(1);
    scene.pageBox = QRectF(0, 0, SIZE, SIZE);
    PDFRasterDrawListSettings drawListSettings;
    drawListSettings.size = QSize(SIZE, SIZE);
    drawListSettings.cms = PDFCMSPointer(new PDFCMSGeneric());
    const PDFDocument document;
    PDFICCProfileCache iccProfileCache;
    drawListSettings.pageColorSpace = PDFAbstractColorSpace::createDeviceColorSpaceByName(nullptr, &document, &iccProfileCache, "DeviceRGB");
    const PDFRasterDrawList drawList(scene, drawListSettings);
    PDFRasterFloatSink sink(drawList);
    PDFTileRenderer renderer(drawList, sink);
    RasterShadingMeshTestControl control;
    QVERIFY(drawList.isValid());
    QVERIFY(renderer.drawTile(0, &control));
    QVERIFY(!renderer.isCanceled());

    // Small triangles beside each other, or one curved patch with thousands of cells
    Data data(isPatch);
    if (isPatch)
    {
        data.addPatch([](int column, int row) { return QPointF(10.0 + 60.0 * column + (row % 3 == 0 ? 0.0 : 400.0 * (column - 1)), 10.0 + 60.0 * row + (column % 3 == 0 ? 0.0 : 400.0 * (row - 1))); });
    }
    else
    {
        for (int i = 0; i < 90 * 90; ++i)
        {
            const QPointF corner(10.0 + 2.0 * (i % 90), 10.0 + 2.0 * (i / 90));
            data.addTriangle({ corner, corner + QPointF(1.75, 0), corner + QPointF(0, 1.75) }, 0.5f);
        }
    }
    Image::Settings settings;
    settings.tileSize = 256;
    Image complete(data, settings);
    complete.draw();
    settings.renderer = &renderer;
    Image asked(data, settings);
    asked.draw();
    QCOMPARE(asked.getPaintedCount(), complete.getPaintedCount());

    // Only what is drawn between two questions
    control.cancel();
    Image canceled(data, settings);
    canceled.draw();
    QVERIFY2(canceled.getPaintedCount() < complete.getPaintedCount() / 10, qPrintable(QString("%1 of %2").arg(canceled.getPaintedCount()).arg(complete.getPaintedCount())));
    QVERIFY2(isPatch || canceled.markCount < complete.markCount / 10, qPrintable(QString("%1 of %2").arg(canceled.markCount).arg(complete.markCount)));
}

QTEST_MAIN(RasterShadingMeshTest)

#include "tst_rastershadingmeshtest.moc"
