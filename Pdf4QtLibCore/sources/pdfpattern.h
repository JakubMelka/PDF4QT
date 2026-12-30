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

#ifndef PDFPATTERN_H
#define PDFPATTERN_H

#include "pdfobject.h"
#include "pdffunction.h"
#include "pdfcolorspaces.h"
#include "pdfmeshqualitysettings.h"
#include "pdfcolorconvertor.h"
#include "pdfshadinggeometry.h"
#include "pdfshadinggradient.h"

#include <QTransform>
#include <QPainterPath>

#include <memory>

namespace pdf
{
class PDFBitReader;
class PDFPattern;
class PDFTilingPattern;
class PDFShadingPattern;

using PDFPatternPtr = std::shared_ptr<PDFPattern>;

enum class PatternType
{
    Invalid = 0,
    Tiling = 1,
    Shading = 2,
};

enum class ShadingType
{
    Invalid = 0,
    Function = 1,
    Axial = 2,
    Radial = 3,
    FreeFormGouradTriangle = 4,
    LatticeFormGouradTriangle = 5,
    CoonsPatchMesh = 6,
    TensorProductPatchMesh = 7
};

/// Mesh consisting of triangles, or a gradient (axial and radial shading), whose
/// colors are computed directly, when it is painted
class PDF4QTLIBCORESHARED_EXPORT PDFMesh
{
public:
    explicit PDFMesh() = default;

    struct Triangle
    {
        uint32_t v1 = 0;
        uint32_t v2 = 0;
        uint32_t v3 = 0;

        QRgb color;
    };

    /// Adds vertex. Returns index of added vertex.
    /// \param vertex Vertex to be added
    /// \returns Index of the added vertex
    inline uint32_t addVertex(const QPointF& vertex) { const size_t index = m_vertices.size(); m_vertices.emplace_back(vertex); return static_cast<uint32_t>(index); }

    /// Adds triangle. Returns index of added triangle.
    /// \param triangle Triangle to be added
    /// \returns Index of the added vertex
    inline uint32_t addTriangle(const Triangle& triangle) { const size_t index = m_triangles.size(); m_triangles.emplace_back(triangle); return static_cast<uint32_t>(index); }

    /// Adds quad. Vertices are in clockwise order (so, we have edges v1-v2, v2-v3, v3-v4, v4-v1).
    /// \param v1 First vertex (for example, topleft)
    /// \param v2 Second vertex (for example, topright)
    /// \param v3 Third vertex (for example, bottomright)
    /// \param v4 Fourth vertex (for example, bottomleft)
    /// \param color Color of the quad.
    inline void addQuad(uint32_t v1, uint32_t v2, uint32_t v3, uint32_t v4, QRgb color) { addTriangle({v1, v2, v3, color}); addTriangle({ v1, v3, v4, color}); }

    /// Paints the mesh on the painter. The background, and then the triangles (or the gradient), are painted in
    /// the pixels of the device to an opaque picture, which is then painted at once with the opacity. So, the
    /// triangles are joined without seams, a triangle painted over another one hides it, and the opacity
    /// is applied only once in each place. Only the edges of the mesh and of the bounding path are smoothed.
    /// An opaque mesh is written to a vector file (PDF, SVG) as shapes. The picture is
    /// computed in more threads, if PDFExecutionPolicy allows it for the content of a page.
    /// \param painter Painter, onto which is mesh drawn
    /// \param alpha Opacity factor
    /// \param deviceClip Thin rectangle in the device, by which the mesh is clipped exactly (PDFPainterClip), an invalid one = no clip
    void paint(QPainter* painter, PDFReal alpha, const QRectF& deviceClip = QRectF()) const;

    /// Paints the background path and each triangle of the mesh (a gradient is divided into triangles) as a separate
    /// opaque shape. It is intended for paint devices, which collect the shapes, not for
    /// a picture (there would be seams between the triangles).
    /// \param painter Painter, onto which is mesh drawn
    void paintTriangles(QPainter* painter) const;

    /// Transforms the mesh according to the matrix transform
    /// \param matrix Matrix transform to be performed
    void transform(const QTransform& matrix);

    /// Reserves memory for meshing - both number of vertices and triangles.
    /// Use this function, if number of vertices and triangles is known.
    /// \param vertexCount Vertex count
    /// \param triangleCount Triangle count
    void reserve(size_t vertexCount, size_t triangleCount) { m_vertices.reserve(vertexCount); m_triangles.reserve(triangleCount); }

    const QPainterPath& getBoundingPath() const { return m_boundingPath; }
    void setBoundingPath(const QPainterPath& path) { m_boundingPath = path; }

    /// Sets the path, by which the triangles and the gradient are clipped, but not
    /// the background (/BBox of a shading with a background)
    void setShadingPath(QPainterPath path) { m_shadingPath = qMove(path); }
    const QPainterPath& getShadingPath() const { return m_shadingPath; }

    /// Sets the vertex array to the mesh
    /// \param vertices New vertex array
    void setVertices(std::vector<QPointF>&& vertices) { m_vertices = qMove(vertices); }

    /// Sets the triangle array to the mesh
    /// \param triangles New triangle array
    void setTriangles(std::vector<Triangle>&& triangles) { m_triangles = qMove(triangles); }

    /// Merges the vertices/triangles (renumbers triangle indices) to this mesh.
    /// Algorithm assumes that vertices/triangles are numbered from zero.
    /// \param vertices Added vertex array
    /// \param triangles Added triangle array
    void addMesh(std::vector<QPointF>&& vertices, std::vector<Triangle>&& triangles);

    /// Returns vertex at given index
    /// \param index Index of the vertex
    const QPointF& getVertex(size_t index) const { return m_vertices[index]; }

    /// Returns triangle center. Triangles vertice indices must be valid.
    /// \param triangle Triangle
    QPointF getTriangleCenter(const Triangle& triangle) const;

    /// Sets the background path, which is painted before the triangles (so it can be also under them). In
    /// order to draw background properly, the background color must be set to a valid color.
    /// \param path Background path
    void setBackgroundPath(QPainterPath path) { m_backgroundPath = qMove(path); }

    /// Sets the background color (background path is then painted with this color, if it is not
    /// empty), if color is invalid, it turns off background painting.
    /// \param backgroundColor Background color
    void setBackgroundColor(QColor backgroundColor) { m_backgroundColor = backgroundColor; }

    /// Sets the gradient, which is painted in place of the triangles
    void setGradient(PDFShadingGradient gradient) { m_gradient = std::move(gradient); }

    /// Returns the gradient, which is painted in place of the triangles (it can be empty)
    const PDFShadingGradient& getGradient() const { return m_gradient; }

    /// Sets the area, out of which the mesh isn't painted (there can be triangles, which aren't
    /// divided there). If it is invalid, then the mesh is painted everywhere.
    void setArea(const QRectF& area) { m_area = area; }

    /// Returns true, if mesh is empty
    bool isEmpty() const { return m_vertices.empty() && m_gradient.isEmpty(); }

    /// The triangles of the mesh (indices of getVertex and the color of each one)
    const std::vector<Triangle>& getTriangles() const { return m_triangles; }

    /// Returns estimate of number of bytes, which this mesh occupies in memory
    qint64 getMemoryConsumptionEstimate() const;

    /// Apply color conversion
    void convertColors(const PDFColorConvertor& colorConvertor);

private:
    /// Returns true, if background is painted
    bool hasBackground() const { return !m_backgroundPath.isEmpty() && m_backgroundColor.isValid(); }

    /// Returns true, if the path (it can be empty) clips something in the rectangle, so it isn't a
    /// rectangle with horizontal and vertical edges in the device, which contains the whole one
    /// \param path Path in the space of the mesh
    /// \param deviceTransform Transformation of the mesh to the device
    /// \param rect Rectangle in the device
    static bool isClipped(const QPainterPath& path, const QTransform& deviceTransform, const QRect& rect);

    /// Keeps only the part of the picture, which is inside of the path, and applies the opacity. Returns
    /// false, if there is not enough memory.
    /// \param picture Picture
    /// \param path Path in the space of the mesh
    /// \param meshToPicture Transformation of the mesh to the picture
    /// \param opacity Black color with the opacity
    static bool clipPicture(QImage& picture, const QPainterPath& path, const QTransform& meshToPicture, const QColor& opacity);

    /// Paints an opaque mesh to a vector file
    void paintVectorFile(QPainter* painter) const;

    /// Sets the clipping of the shading, and paints the background
    void beginShapes(QPainter* painter) const;

    /// Paints each triangle as a separate shape
    /// \param isOutlined Draw also outlines of the triangles by the
    ///        thinnest line, which hides the seams between them
    void paintTriangles(QPainter* painter, bool isOutlined) const;

    std::vector<QPointF> m_vertices;
    std::vector<Triangle> m_triangles;
    PDFShadingGradient m_gradient;
    QRectF m_area;
    QPainterPath m_boundingPath;
    QPainterPath m_shadingPath;
    QPainterPath m_backgroundPath;
    QColor m_backgroundColor;
};

/// Represents tiling/shading pattern
class PDF4QTLIBCORESHARED_EXPORT PDFPattern
{
public:
    explicit PDFPattern() = default;
    virtual ~PDFPattern() = default;

    virtual PatternType getType() const = 0;
    virtual const PDFShadingPattern* getShadingPattern() const = 0;
    virtual const PDFTilingPattern* getTilingPattern() const = 0;

    /// Returns bounding box in the shadings target coordinate system (not in
    /// pattern coordinate system).
    const QRectF& getBoundingBox() const { return m_boundingBox; }

    /// Is there a bounding box? One without an area is a bounding box too, nothing is inside of it.
    bool hasBoundingBox() const { return m_boundingBox.width() >= 0.0; }

    /// Returns transformation matrix from pattern space to the default
    /// target space.
    const QTransform& getMatrix() const { return m_matrix; }

    /// Create pattern from the object. If error occurs, exception is thrown
    /// \param colorSpaceDictionary Color space dictionary
    /// \param document Document, owning the pdf object
    /// \param iccProfileCache Cache of the decoded ICC profiles of the document (can be nullptr)
    /// \param object Object defining the pattern
    /// \param cms Color management system
    /// \param intent Rendering intent
    /// \param reporter Error reporter
    static PDFPatternPtr createPattern(const PDFDictionary* colorSpaceDictionary,
                                       const PDFDocument* document,
                                       const PDFICCProfileCache* iccProfileCache,
                                       const PDFObject& object,
                                       const PDFCMS* cms,
                                       RenderingIntent intent,
                                       PDFRenderErrorReporter* reporter);

    /// Create shading pattern from the object. If error occurs, exception is thrown
    /// \param colorSpaceDictionary Color space dictionary
    /// \param document Document, owning the pdf object
    /// \param iccProfileCache Cache of the decoded ICC profiles of the document (can be nullptr)
    /// \param object Object defining the shading
    /// \param matrix Matrix converting reference coordinate system to the device coordinate system
    /// \param patternGraphicState Pattern graphic state
    /// \param cms Color management system
    /// \param intent Rendering intent
    /// \param reporter Error reporter
    /// \param ignoreBackgroundColor If set, then ignores background color, even if it is present
    static PDFPatternPtr createShadingPattern(const PDFDictionary* colorSpaceDictionary,
                                              const PDFDocument* document,
                                              const PDFICCProfileCache* iccProfileCache,
                                              const PDFObject& shadingObject,
                                              const QTransform& matrix,
                                              const PDFObject& patternGraphicState,
                                              const PDFCMS* cms,
                                              RenderingIntent intent,
                                              PDFRenderErrorReporter* reporter,
                                              bool ignoreBackgroundColor);

protected:
    /// The bounding box of a shading without one
    static QRectF getMissingBoundingBox() { return QRectF(0.0, 0.0, -1.0, -1.0); }

    QRectF m_boundingBox = getMissingBoundingBox();
    QTransform m_matrix;
};

class PDFInvalidPattern : public PDFPattern
{
public:
    explicit PDFInvalidPattern() = default;

    virtual PatternType getType() const override { return PatternType::Invalid; }
    virtual const PDFShadingPattern* getShadingPattern() const override { return nullptr; }
    virtual const PDFTilingPattern* getTilingPattern() const override { return nullptr; }
};

class PDFTilingPattern : public PDFPattern
{
public:
    explicit PDFTilingPattern() = default;

    virtual PatternType getType() const override { return PatternType::Tiling; }
    virtual const PDFShadingPattern* getShadingPattern() const override { return nullptr; }
    virtual const PDFTilingPattern* getTilingPattern() const override { return this; }

    enum class PaintType
    {
        Colored = 1,
        Uncolored = 2,
        Invalid = 3
    };

    enum class TilingType
    {
        ConstantSpacing = 1,
        NoDistortion = 2,
        ConstantSpacingAndFasterTiling = 3,
        Invalid
    };

    PaintType getPaintingType() const { return m_paintType; }
    TilingType getTilingType() const { return m_tilingType; }
    PDFReal getXStep() const { return m_xStep; }
    PDFReal getYStep() const { return m_yStep; }
    const PDFObject& getResources() const { return m_resources; }
    const QByteArray& getContent() const { return m_content; }

private:
    friend class PDFPattern;

    PaintType m_paintType = PaintType::Colored;
    TilingType m_tilingType = TilingType::ConstantSpacing;
    PDFReal m_xStep = 0.0;
    PDFReal m_yStep = 0.0;
    PDFObject m_resources;
    QByteArray m_content;
};

/// Compute color of sample points from shading pattern. Some sampler implementation
/// uses numerical algorithms (such as Newton-Raphson method for type 6/7 shading), so
/// calculation can be very slow for some types of shadings.
class PDF4QTLIBCORESHARED_EXPORT PDFShadingSampler
{
public:
    explicit inline PDFShadingSampler(const PDFShadingPattern* pattern) :
        m_pattern(pattern)
    {

    }
    virtual ~PDFShadingSampler() = default;

    /// Try to compute color of the point in device space coordinates in the shading. If color
    /// can't be computed, then false is returned, otherwise true is returned.
    /// \param devicePoint Point in device space coordinates
    /// \param outputBuffer Color output buffer (where computed color is stored)
    /// \param limit Maximal number of the steps of numerical calculation algorithms (for type 6/7 shading only)
    virtual bool sample(const QPointF& devicePoint, PDFColorBuffer outputBuffer, int limit) const = 0;

    /// Fill background color to the output buffer. If the background color is not filled,
    /// or is invalid, then false is returned, otherwise true is returned.
    bool fillBackgroundColor(PDFColorBuffer outputBuffer) const;

protected:
    const PDFShadingPattern* m_pattern;
};

/// A limit of the triangles of one meshing (PDFShadingPattern::createMesh with a limit; the canvas
/// of Edit Content draws a mesh of at most 200 000 triangles)
struct PDFMeshLimit
{
    size_t maximumTriangleCount = 0;    ///< Most triangles of the mesh
    bool isExceeded = false;            ///< Set by the meshing, which stopped, because the mesh would have more triangles (the mesh is empty then)
};

/// Shading pattern - smooth color distribution along the pattern's space
class PDF4QTLIBCORESHARED_EXPORT PDFShadingPattern : public PDFPattern
{
public:
    explicit PDFShadingPattern() = default;

    virtual PatternType getType() const override;
    virtual ShadingType getShadingType() const = 0;
    virtual const PDFShadingPattern* getShadingPattern() const override { return this; }
    virtual const PDFTilingPattern* getTilingPattern() const override { return nullptr; }

    /// Creates a colored mesh using settings. Mesh is generated in device space
    /// coordinate system. You must transform the mesh, if you want to
    /// use it in another coordinate system.
    /// \param settings Meshing settings
    /// \param cms Color management system
    /// \param intent Rendering intent
    /// \param reporter Error reporter
    /// \param operationControl Operation control
    PDFMesh createMesh(const PDFMeshQualitySettings& settings,
                       const PDFCMS* cms, RenderingIntent intent,
                       PDFRenderErrorReporter* reporter,
                       const PDFOperationControl* operationControl) const
    {
        return createMesh(settings, cms, intent, reporter, operationControl, nullptr);
    }

    /// Creates the mesh as createMesh above with a limit of its triangles. The meshing stops, as
    /// soon as the mesh would have more than limit->maximumTriangleCount triangles: it sets
    /// limit->isExceeded and returns an empty mesh. The triangles the data define are counted
    /// before anything is allocated for them (type 4: the vertices of the data - 2; type 5: two per
    /// cell of the lattice; types 6, 7: two per patch the data can hold, the patches of the least
    /// size; type 1: two per cell of the grid of the resolution tried);
    /// their subdivision is counted as it goes. A meshing with a limit is canceled by
    /// \p operationControl between blocks of triangles (an empty mesh). Without a limit (nullptr)
    /// the mesh is the one of the renderer: only what touches the meshing area is
    /// divided, and at most into MAXIMUM_TRIANGLE_COUNT triangles, then the
    /// triangles are larger. Types 2, 3 have no triangles (\sa PDFMesh::getGradient).
    /// \param limit The limit; nullptr = none
    virtual PDFMesh createMesh(const PDFMeshQualitySettings& settings,
                               const PDFCMS* cms, RenderingIntent intent,
                               PDFRenderErrorReporter* reporter,
                               const PDFOperationControl* operationControl,
                               PDFMeshLimit* limit) const = 0;

    /// Returns patterns graphic state. This state must be applied before
    /// the shading pattern is painted to the target device.
    const PDFObject& getPatternGraphicState() const { return m_patternGraphicState; }

    /// Returns color space of the pattern.
    const PDFAbstractColorSpace* getColorSpace() const;

    /// Returns color space pointer
    const PDFColorSpacePointer& getColorSpacePtr() const { return m_colorSpace; }

    /// Returns patterns background color (if pattern has background color).
    /// If pattern has not background color, then invalid color is returned.
    const QColor& getBackgroundColor() const { return m_backgroundColor; }

    /// Returns original background color (in color space of the shading pattern)
    const PDFColor& getOriginalBackgroundColor() const { return m_originalBackgroundColor; }

    /// Returns true, if shading pattern should be anti-aliased
    bool isAntialiasing() const { return m_antiAlias; }

    /// Returns matrix transforming pattern space to device space
    QTransform getPatternSpaceToDeviceSpaceMatrix(const PDFMeshQualitySettings& settings) const;

    /// Returns matrix transforming pattern space to device space
    QTransform getPatternSpaceToDeviceSpaceMatrix(const QTransform& userSpaceToDeviceSpaceMatrix) const;

    /// Create sampler which can compute shading colors in device space coordinates. If sampler can't
    /// be created (or shading is invalid), then nullptr is returned.
    /// \param userSpaceToDeviceSpaceMatrix Matrix, which transforms user space points
    ///        (user space is target space of the shading) to the device space of the paint device.
    virtual PDFShadingSampler* createSampler(QTransform userSpaceToDeviceSpaceMatrix) const;

protected:
    friend class PDFPattern;

    /// Returns true, if all colorants of the color space are None, so the
    /// shading has no visible output (ISO 32000-2, 8.6.6.4).
    bool isNoneColorSpace() const;

    /// Returns a mesh without triangles, which has only the background
    /// and the bounding path of the shading.
    PDFMesh createEmptyMesh(const PDFMeshQualitySettings& settings) const;

    /// Applies the color functions of one variable (one function for all components, or one function for each of
    /// them). Without a function, the parameter is the only component.
    /// \param functions Color functions
    /// \param t Input of the functions
    /// \param colorBegin Begin of the buffer, where the color is stored
    /// \param colorEnd End of the buffer (size of the buffer must be equal to the number of color components)
    static PDFFunction::FunctionResult applyFunctions(const std::vector<PDFFunctionPtr>& functions, PDFReal t, PDFReal* colorBegin, PDFReal* colorEnd);

    /// Returns the colors (red, green and blue component) of the shading, which depend on one parameter. The
    /// parameter is mapped linearly to the range from 0 to 1.
    /// \param functions Color functions, \sa applyFunctions
    /// \param start Input of the functions for the parameter 0
    /// \param end Input of the functions for the parameter 1
    /// \param isErrorIgnored An error of a function gives an arbitrary color, otherwise an exception is thrown
    PDFShadingColors createColors(const std::vector<PDFFunctionPtr>& functions,
                                  PDFReal start,
                                  PDFReal end,
                                  bool isErrorIgnored,
                                  const PDFCMS* cms,
                                  RenderingIntent intent,
                                  PDFRenderErrorReporter* reporter) const;

    /// A mesh of \p triangleCount triangles is over the limit: sets limit->isExceeded then (no
    /// limit: never)
    static bool isOverLimit(PDFMeshLimit* limit, PDFReal triangleCount);

    /// The parts of a shading are divided at most into this number of triangles (the parts
    /// themselves are always painted, their number is limited by the size of the data).
    static constexpr size_t MAXIMUM_TRIANGLE_COUNT = 1 << 18;

    /// A meshing with a limit asks the operation control after this many triangles of the data
    static constexpr size_t MESH_LIMIT_CANCEL_BLOCK = 1024;

    PDFObject m_patternGraphicState;
    PDFColorSpacePointer m_colorSpace;
    QColor m_backgroundColor;
    PDFColor m_originalBackgroundColor;
    bool m_antiAlias = false;
};

class PDFSingleDimensionShading : public PDFShadingPattern
{
public:
    explicit PDFSingleDimensionShading() = default;

    const std::vector<PDFFunctionPtr>& getFunctions() const { return m_functions; }
    const QPointF& getStartPoint() const { return m_startPoint; }
    const QPointF& getEndPoint() const { return m_endPoint; }
    PDFReal getDomainStart() const { return m_domainStart; }
    PDFReal getDomainEnd() const { return m_domainEnd; }
    bool isExtendStart() const { return m_extendStart; }
    bool isExtendEnd() const { return m_extendEnd; }

    /// Returns geometry of the shading in the target space of the shading
    virtual PDFShadingGeometry getGeometry() const = 0;

    /// Computes the color of the shading (in the color space of the shading) for the
    /// parameter of its geometry, which must be in the range from 0 to 1.
    /// \param parameter Parameter of the geometry
    /// \param colorBegin Begin of the buffer, where the color is stored
    /// \param colorEnd End of the buffer (size of the buffer must be equal to the number of color components)
    PDFFunction::FunctionResult getShadingColor(PDFReal parameter, PDFReal* colorBegin, PDFReal* colorEnd) const;

    virtual PDFMesh createMesh(const PDFMeshQualitySettings& settings,
                               const PDFCMS* cms,
                               RenderingIntent intent,
                               PDFRenderErrorReporter* reporter,
                               const PDFOperationControl* operationControl,
                               PDFMeshLimit* limit) const override;
    virtual PDFShadingSampler* createSampler(QTransform userSpaceToDeviceSpaceMatrix) const override;

protected:
    friend class PDFPattern;

    std::vector<PDFFunctionPtr> m_functions;
    QPointF m_startPoint;
    QPointF m_endPoint;
    PDFReal m_domainStart = 0.0;
    PDFReal m_domainEnd = 1.0;
    bool m_extendStart = false;
    bool m_extendEnd = false;
};

class PDFFunctionShading : public PDFShadingPattern
{
public:
    explicit PDFFunctionShading() = default;

    virtual ShadingType getShadingType() const override;
    virtual PDFMesh createMesh(const PDFMeshQualitySettings& settings,
                               const PDFCMS* cms,
                               RenderingIntent intent,
                               PDFRenderErrorReporter* reporter,
                               const PDFOperationControl* operationControl,
                               PDFMeshLimit* limit) const override;
    virtual PDFShadingSampler* createSampler(QTransform userSpaceToDeviceSpaceMatrix) const override;

    const QRectF& getDomain() const { return m_domain; }
    const QTransform& getDomainToTargetTransform() const { return m_domainToTargetTransform; }
    const std::vector<PDFFunctionPtr>& getFunctions() const { return m_functions; }

private:
    friend class PDFPattern;

    QRectF m_domain; ///< Domain of the color function
    QTransform m_domainToTargetTransform; ///< Transformation mapping from domain to shading coordinate space
    std::vector<PDFFunctionPtr> m_functions; ///< Color functions
};

class PDFAxialShading : public PDFSingleDimensionShading
{
public:
    explicit PDFAxialShading() = default;

    virtual ShadingType getShadingType() const override;
    virtual PDFShadingGeometry getGeometry() const override;

private:
    friend class PDFPattern;
};

class PDFRadialShading : public PDFSingleDimensionShading
{
public:
    explicit PDFRadialShading() = default;

    virtual ShadingType getShadingType() const override;
    virtual PDFShadingGeometry getGeometry() const override;

    PDFReal getR0() const { return m_r0; }
    PDFReal getR1() const { return m_r1; }

private:
    friend class PDFPattern;

    PDFReal m_r0 = 0.0;
    PDFReal m_r1 = 0.0;
};

/// Data of a shading of the types 4 to 7 as they are in the document, in the space of the shading. The colors are in the color space of the shading (those
/// of an Indexed one are converted to its base), or they are parameters of its functions.
struct PDF4QTLIBCORESHARED_EXPORT PDFShadingMeshData
{
    static constexpr size_t PATCH_POINT_COUNT = 16;

    bool isPatchMesh = false;           ///< Types 6 and 7
    size_t componentCount = 0;          ///< Values of one color
    std::vector<QPointF> points;        ///< Vertices, or the points of the patches: P[u][v] is points[16 * patch + 4 * u + v]
    std::vector<float> colors;          ///< Colors of the vertices, or of the corners of the patches (PDFTensorPatch::ColorIndex)
    std::vector<uint32_t> triangles;    ///< Three vertices for each triangle, empty for patches
    bool isComplete = true;             ///< False: the data are wrong at some place, everything before it is here
    bool isLimited = false;             ///< There is more than the limit of the caller
    bool isCanceled = false;            ///< The rest is not read, the data have no meaning

    /// Size of the memory in bytes
    size_t getMemorySize() const { return points.capacity() * sizeof(QPointF) + colors.capacity() * sizeof(float) + triangles.capacity() * sizeof(uint32_t); }

    size_t getPatchCount() const { return isPatchMesh ? points.size() / PATCH_POINT_COUNT : 0; }

    /// Returns the color of a vertex, or of a corner
    PDFColor getColor(size_t index) const;
};

class PDFType4567Shading : public PDFShadingPattern
{
public:
    static constexpr size_t CONTROL_PERIOD = 4096;

    explicit PDFType4567Shading() = default;

    /// Reads the triangles or the patches of the document
    /// \param maximumCount Largest number of the vertices or of the patches
    /// \param operationControl Asked once for CONTROL_PERIOD vertices or patches
    virtual PDFShadingMeshData readMeshData(size_t maximumCount, const PDFOperationControl* operationControl = nullptr) const = 0;

    /// Returns a key of everything that readMeshData uses: shadings with the same key have the same data. An Indexed color space is compared by its object.
    virtual QByteArray getDataKey() const;

    /// Color functions, empty = the colors of the data are in the color space
    const std::vector<PDFFunctionPtr>& getFunctions() const { return m_functions; }

    /// Returns color for given color or function parameter
    PDFColor getColor(PDFColor colorOrFunctionParameter) const;

protected:
    friend class PDFPattern;

    /// Returns true, if two colors (or parameters of the function) are so similar, that the
    /// area between them can be painted by a single color.
    /// \param color1 First color or function parameter
    /// \param color2 Second color or function parameter
    /// \param colors Colors of the shading, \sa createParameterColors
    /// \param tolerance Color tolerance
    bool isSimilarColor(const PDFColor& color1, const PDFColor& color2, const PDFShadingColors& colors, PDFReal tolerance) const;

    /// Returns the range of the only value, which defines a color
    std::pair<PDFReal, PDFReal> getParameterRange() const;

    /// If a color is defined by one value (the parameter of the color function, or the only component of the color
    /// space), then the colors for its whole range are returned, otherwise an empty object is returned.
    PDFShadingColors createParameterColors(const PDFCMS* cms, RenderingIntent intent, PDFRenderErrorReporter* reporter) const;

    /// Reads an edge flag from the data, only two lowest bits are used (ISO 32000-2, Table 81 and Table 83)
    uint8_t readFlag(PDFBitReader& reader) const;

    /// Reads a point from the data
    QPointF readPoint(PDFBitReader& reader) const;

    /// Reads a color (or a parameter of the color function) from the data. An index
    /// of the indexed color space is converted to the color of its base color space.
    void readColor(PDFBitReader& reader, PDFColorComponent* color) const;

    /// Returns the number of the vertices in the data (types 4 and 5)
    size_t getVertexCount() const;

    /// Reads the vertices of the types 4 and 5
    /// \param flags Edge flags of the type 4, else nullptr
    void readVertices(size_t maximumCount, PDFShadingMeshData& data, std::vector<uint8_t>* flags, const PDFOperationControl* operationControl) const;

    using InitializeFunction = std::function<void(std::vector<QPointF>&&, size_t)>;
    using AddTriangleFunction = std::function<void(const std::array<uint32_t, 3>&, const std::array<PDFColor, 3>&)>;

    /// Calls the functions for the vertices in the device space and for each triangle (types 4 and 5)
    /// \returns false, if the data are wrong
    bool processTriangles(const InitializeFunction& initializeMeshFunction, const AddTriangleFunction& addTriangle, const QTransform& userSpaceToDeviceSpaceMatrix) const;

    /// Returns the color of the base color space for the index of the indexed color space
    PDFColor getBaseColor(PDFColorComponent index) const;

    /// Mesh, to which the triangles are added, and the data needed to compute their colors
    struct MeshContext
    {
        const PDFMeshQualitySettings& settings;
        PDFMesh& mesh;
        const PDFShadingColors& colors;     ///< \sa createParameterColors
        const PDFCMS* cms = nullptr;
        RenderingIntent intent = RenderingIntent::Unknown;
        PDFRenderErrorReporter* reporter = nullptr;
        PDFMeshLimit* limit = nullptr;
    };

    /// Each division halves an edge, so the triangle is negligible after this number of divisions
    static constexpr int MAXIMUM_DIVISION_DEPTH = 64;

    /// Returns the largest number of divisions of a triangle, so the mesh has at most MAXIMUM_TRIANGLE_COUNT triangles, and
    /// each triangle of the data can be divided, even if all previous ones were divided as much as possible.
    /// \param mesh Mesh with the previous triangles
    /// \param remainingCount Number of the triangles of the data, which are not in the mesh yet
    /// \param limit Limit of the caller. It has its own maximum, so the divisions are not limited here.
    static int getMaximumDepth(const PDFMesh& mesh, size_t remainingCount, const PDFMeshLimit* limit);

    /// Adds a triangle to the mesh. It is divided, if its color isn't constant. Triangles,
    /// which don't touch the meshing area, are left out.
    /// \param context Mesh
    /// \param vertices Vertices of the triangle (they are already in the mesh)
    /// \param colors Colors of the vertices, or parameters of the color function
    /// \param maximumDepth Maximal number of further divisions
    void addSubdividedTriangles(const MeshContext& context, const std::array<uint32_t, 3>& vertices, const std::array<PDFColor, 3>& colors, int maximumDepth) const;

    uint8_t m_bitsPerCoordinate = 0;
    uint8_t m_bitsPerComponent = 0;
    uint8_t m_bitsPerFlag = 0;
    PDFReal m_xmin = 0.0;
    PDFReal m_xmax = 0.0;
    PDFReal m_ymin = 0.0;
    PDFReal m_ymax = 0.0;
    std::vector<PDFReal> m_limits;
    size_t m_colorComponentCount = 0;   ///< Number of the values, which define a color in the data

    /// Indexed color space of the data. Colors are never interpolated in it, so the color
    /// space of the shading is its base color space (ISO 32000-2, 8.7.4.4).
    PDFColorSpacePointer m_indexedColorSpace;

    /// Color functions. This array can be empty. If it is empty,
    /// then colors should be determined directly from color space.
    std::vector<PDFFunctionPtr> m_functions;

    /// Data of the shading, containing triangles and colors
    QByteArray m_data;
};

class PDFFreeFormGouradTriangleShading : public PDFType4567Shading
{
public:
    explicit PDFFreeFormGouradTriangleShading() = default;

    virtual ShadingType getShadingType() const override;
    virtual PDFMesh createMesh(const PDFMeshQualitySettings& settings,
                               const PDFCMS* cms,
                               RenderingIntent intent,
                               PDFRenderErrorReporter* reporter,
                               const PDFOperationControl* operationControl,
                               PDFMeshLimit* limit) const override;
    virtual PDFShadingSampler* createSampler(QTransform userSpaceToDeviceSpaceMatrix) const override;
    virtual PDFShadingMeshData readMeshData(size_t maximumCount, const PDFOperationControl* operationControl = nullptr) const override;

private:
    friend class PDFPattern;
};

class PDFLatticeFormGouradTriangleShading : public PDFType4567Shading
{
private:
    using BaseClass = PDFType4567Shading;

public:
    explicit PDFLatticeFormGouradTriangleShading() = default;

    virtual QByteArray getDataKey() const override;
    virtual ShadingType getShadingType() const override;
    virtual PDFMesh createMesh(const PDFMeshQualitySettings& settings,
                               const PDFCMS* cms,
                               RenderingIntent intent,
                               PDFRenderErrorReporter* reporter,
                               const PDFOperationControl* operationControl,
                               PDFMeshLimit* limit) const override;
    virtual PDFShadingSampler* createSampler(QTransform userSpaceToDeviceSpaceMatrix) const override;
    virtual PDFShadingMeshData readMeshData(size_t maximumCount, const PDFOperationControl* operationControl = nullptr) const override;

private:
    friend class PDFPattern;

    PDFInteger m_verticesPerRow = 0;
};

class PDFTensorPatch
{
public:
    enum ColorIndex
    {
        C_00 = 0,
        C_03 = 1,
        C_33 = 2,
        C_30 = 3
    };

    using PointMatrix = std::array<std::array<QPointF, 4>, 4>;
    using Colors = std::array<PDFColor, 4>;

    explicit inline PDFTensorPatch(PointMatrix P, Colors colors) : m_P(P), m_colors(colors) { computeBoundingRectangle(); }

    /// Calculates value at point in the patch.
    /// \param u Horizontal coordinate of the patch, must be in range [0, 1]
    /// \param v Vertical coordinate of the patch, must be in range [0, 1]
    QPointF getValue(PDFReal u, PDFReal v) const;

    /// Calculates value at point in the patch, possibly derivation, if derivation
    /// variables are positive.
    /// \param u Horizontal coordinate of the patch, must be in range [0, 1]
    /// \param v Vertical coordinate of the patch, must be in range [0, 1]
    /// \param derivativeOrderU Derivation order in direction u (0 means no derivation)
    /// \param derivativeOrderV Derivation order in direction v (0 means no derivation)
    QPointF getValue(PDFReal u, PDFReal v, int derivativeOrderU, int derivativeOrderV) const;

    /// Tries to find value (u,v) using Newton-Raphson numerical algorithm method.
    /// This can fail and when it fails, false is returned. As initial point, input uv
    /// is considered. Also, if maximal number of steps is reached, false is returned.
    /// \param[in,out] u Output value of u (passed value is used as a seed)
    /// \param[in,out] v Output value of v (passed value is used as a seed)
    /// \param x Input x coordinate, for which we want to compute (u, v)
    /// \param y Input y coordinate, for which we want to compute (u, v)
    /// \param epsilon Epsilon, when distance from the getValue(u, v) and (x, y)
    ///                is less than epsilon, convergence is reached
    /// \param maximalNumberOfSteps Maximal number of steps of Newton-Raphson algorithm
    bool getUV(PDFReal& u, PDFReal& v, PDFReal x, PDFReal y, PDFReal epsilon, int maximalNumberOfSteps) const;

    /// Returns the bounding box of the control points of the whole patch, so the patch is inside of it
    const QRectF& getBoundingBox() const { return m_boundingBox; }

    /// Returns a bounding box of a part of the patch (of its control points)
    /// \param uv Range of the coordinates of the patch
    QRectF getBoundingBox(const QRectF& uv) const;

    /// Returns true, if the patch folds over itself, so there are more points (u, v) in the same place
    bool isFolded() const;

    /// Returns matrix of control points
    const PointMatrix& getP() const { return m_P; }

    /// Returns colors of corner points
    const Colors& getColors() const { return m_colors; }

private:
    /// Computes Bernstein polynomial B0, B1, B2, B3, for parameter t.
    /// If \p derivative is zero, then it evaluates polynomial's value,
    /// otherwise it computes value of the derivation of Bx, up to degree 3
    /// derivation.
    /// \param index Index of polynomial, from 0 to 3 (B0, B1, B2, B3)
    /// \param t Parameter of polynomial function
    /// \param derivativeOrder Derivative order (0 - value, 1 - first derivation, 2 - second derivation, 3 - third derivation)
    static constexpr PDFReal B(int index, PDFReal t, int derivativeOrder);

    /// Computes Bernstein polynomial B0 for parameter t.
    /// If \p derivative is zero, then it evaluates polynomial's value,
    /// otherwise it computes value of the derivation of B0, up to degree 3
    /// derivation.
    /// \param t Parameter of polynomial function
    /// \param derivativeOrder Derivative order (0 - value, 1 - first derivation, 2 - second derivation, 3 - third derivation)
    static constexpr PDFReal B0(PDFReal t, int derivative);

    /// Computes Bernstein polynomial B1 for parameter t.
    /// If \p derivative is zero, then it evaluates polynomial's value,
    /// otherwise it computes value of the derivation of B1, up to degree 3
    /// derivation.
    /// \param t Parameter of polynomial function
    /// \param derivativeOrder Derivative order (0 - value, 1 - first derivation, 2 - second derivation, 3 - third derivation)
    static constexpr PDFReal B1(PDFReal t, int derivative);

    /// Computes Bernstein polynomial B2 for parameter t.
    /// If \p derivative is zero, then it evaluates polynomial's value,
    /// otherwise it computes value of the derivation of B2, up to degree 3
    /// derivation.
    /// \param t Parameter of polynomial function
    /// \param derivativeOrder Derivative order (0 - value, 1 - first derivation, 2 - second derivation, 3 - third derivation)
    static constexpr PDFReal B2(PDFReal t, int derivative);

    /// Computes Bernstein polynomial B3 for parameter t.
    /// If \p derivative is zero, then it evaluates polynomial's value,
    /// otherwise it computes value of the derivation of B3, up to degree 3
    /// derivation.
    /// \param t Parameter of polynomial function
    /// \param derivativeOrder Derivative order (0 - value, 1 - first derivation, 2 - second derivation, 3 - third derivation)
    static constexpr PDFReal B3(PDFReal t, int derivative);

    static constexpr PDFReal pow2(PDFReal x) { return x * x; }
    static constexpr PDFReal pow3(PDFReal x) { return x * x * x; }

    void computeBoundingRectangle();

    PointMatrix m_P = { };
    Colors m_colors = { };
    QRectF m_boundingBox; ///< Bounding box of the tensor product patch
};

using PDFTensorPatches = std::vector<PDFTensorPatch>;

class PDFTensorProductPatchShadingBase : public PDFType4567Shading
{
public:
    explicit inline PDFTensorProductPatchShadingBase() = default;

    virtual PDFShadingSampler* createSampler(QTransform userSpaceToDeviceSpaceMatrix) const override;

    /// Creates patches in the device space. Colors of the patches are
    /// colors, or parameters of the color function, if the shading has it. \sa getColor
    PDFTensorPatches createPatches(QTransform userSpaceToDeviceSpaceMatrix) const;

protected:
    struct Triangle;

    /// Reads the patches of both types
    PDFShadingMeshData readPatches(size_t maximumCount, bool isTensorProduct, const PDFOperationControl* operationControl) const;

    /// The least size of a triangle of the mesh in the space of the parameters (u, v) of a patch
    static constexpr PDFReal MINIMAL_PATCH_TRIANGLE_SIZE = 1.0 / 1024.0;

    /// Fills the mesh by triangles of the patch. An edge of a triangle is divided only by the properties of
    /// this edge, so both triangles, to which it belongs (also those of neighboring patches), are
    /// divided in the same way, and there are no gaps between them. Triangles, which don't
    /// touch the meshing area, are left out.
    /// \param maximumTriangleCount If the patch has more triangles, then they are not divided any more
    void fillMesh(PDFMesh& mesh, const PDFMeshQualitySettings& settings, const PDFTensorPatch& patch, const PDFShadingColors& colors, const PDFCMS* cms, RenderingIntent intent, PDFRenderErrorReporter* reporter, const PDFOperationControl* operationControl, PDFMeshLimit* limit, size_t maximumTriangleCount) const;
    void fillMesh(PDFMesh& mesh, const PDFMeshQualitySettings& settings, const PDFTensorPatches& patches, const PDFCMS* cms, RenderingIntent intent, PDFRenderErrorReporter* reporter, const PDFOperationControl* operationControl, PDFMeshLimit* limit) const;

    /// The most patches the data can hold (every patch of the least size: one, which shares an
    /// edge with the previous one, ISO 32000-2, 8.7.4.5.7): the bound of the patches createMesh
    /// checks against a limit before createPatches allocates them
    /// \param pointCount The points of a patch of the least size (Coons 8, tensor product 12)
    size_t getMaximumPatchCount(size_t pointCount) const;

    /// Returns number of rows (in the direction v), into which the patch must be divided before its triangles are painted.
    /// If the patch folds over itself, then the point with the largest v is visible, and if v is the
    /// same, then the point with the largest u (ISO 32000-2, 8.7.4.5.7). So triangles
    /// of a row are ordered by u, and the rows are ordered by v.
    /// \param maximumTriangleCount Maximal number of triangles of the patch, each row has two of them at least
    static int getRowCount(const PDFTensorPatch& patch, const PDFMeshQualitySettings& settings, size_t maximumTriangleCount);

    static void addTriangle(std::vector<Triangle>& triangles, const PDFTensorPatch& patch, std::array<QPointF, 3> uvCoordinates);

    /// Returns the color (or the parameter of the color function) in the point of the patch
    static PDFColor getPatchColor(const PDFTensorPatch& patch, const QPointF& uv);

    /// Returns true, if the edge of a triangle is to be divided in its middle
    bool isEdgeDivided(const PDFTensorPatch& patch, const PDFShadingColors& colors, QPointF uv1, QPointF uv2, const PDFMeshQualitySettings& settings) const;

private:
    friend class PDFPattern;
};

class PDFCoonsPatchShading : public PDFTensorProductPatchShadingBase
{
public:
    explicit PDFCoonsPatchShading() = default;

    virtual ShadingType getShadingType() const override;
    virtual PDFMesh createMesh(const PDFMeshQualitySettings& settings,
                               const PDFCMS* cms,
                               RenderingIntent intent,
                               PDFRenderErrorReporter* reporter,
                               const PDFOperationControl* operationControl,
                               PDFMeshLimit* limit) const override;
    virtual PDFShadingMeshData readMeshData(size_t maximumCount, const PDFOperationControl* operationControl = nullptr) const override;

private:
    friend class PDFPattern;
};

class PDFTensorProductPatchShading : public PDFTensorProductPatchShadingBase
{
public:
    explicit PDFTensorProductPatchShading() = default;

    virtual ShadingType getShadingType() const override;
    virtual PDFMesh createMesh(const PDFMeshQualitySettings& settings,
                               const PDFCMS* cms,
                               RenderingIntent intent,
                               PDFRenderErrorReporter* reporter,
                               const PDFOperationControl* operationControl,
                               PDFMeshLimit* limit) const override;
    virtual PDFShadingMeshData readMeshData(size_t maximumCount, const PDFOperationControl* operationControl = nullptr) const override;

private:
    friend class PDFPattern;
};

}   // namespace pdf

#endif // PDFPATTERN_H
