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

#ifndef PDFPAINTER_H
#define PDFPAINTER_H

#include "pdfutils.h"
#include "pdfpattern.h"
#include "pdfrenderer.h"
#include "pdfpagecontentprocessor.h"
#include "pdfpainterutils.h"
#include "pdftextlayout.h"
#include "pdfcolorconvertor.h"
#include "pdfsnapper.h"
#include "pdfimagescaling.h"

#include <QPen>
#include <QBrush>
#include <QElapsedTimer>

namespace pdf
{

/// Base painter, encapsulating common functionality for all PDF painters (for example,
/// direct painter, or painter, which generates list of graphic commands).
class PDFPainterBase : public PDFPageContentProcessor
{
    using BaseClass = PDFPageContentProcessor;

public:
    explicit PDFPainterBase(PDFRenderer::Features features,
                            const PDFPage* page,
                            const PDFDocument* document,
                            const PDFFontCache* fontCache,
                            const PDFICCProfileCache* iccProfileCache,
                            const PDFCMS* cms,
                            const PDFOptionalContentActivity* optionalContentActivity,
                            QTransform pagePointToDevicePointMatrix,
                            const PDFMeshQualitySettings& meshQualitySettings);

    virtual bool isContentSuppressedByOC(PDFObjectReference ocgOrOcmd) override;

protected:
    virtual void performUpdateGraphicsState(const PDFPageContentProcessorState& state) override;
    virtual void performBeginTransparencyGroup(ProcessOrder order, const PDFTransparencyGroup& transparencyGroup) override;
    virtual void performEndTransparencyGroup(ProcessOrder order, const PDFTransparencyGroup& transparencyGroup) override;
    virtual void performBeginTilingPattern(const PDFTilingPatternPainting& painting) override;
    virtual void performEndTilingPattern(const PDFTilingPatternPainting& painting) override;
    virtual void setWorldMatrix(const QTransform& matrix) = 0;
    virtual void setCompositionMode(QPainter::CompositionMode mode) = 0;

    /// Returns current pen
    const QPen& getCurrentPen() { return m_currentPen.get(this, &PDFPainterBase::getCurrentPenImpl); }

    /// Returns current brush
    const QBrush& getCurrentBrush() { return m_currentBrush.get(this, &PDFPainterBase::getCurrentBrushImpl); }

    /// Returns effective stroking alpha from transparency groups and current graphic state. A group is painted
    /// as a whole with the nonstroking alpha of its Do (ISO 32000-2, 11.6.6), whether it is isolated or not. The
    /// painters approximate it by multiplying the alphas of its objects.
    PDFReal getEffectiveStrokingAlpha() const;

    /// Returns effective filling alpha from transparency groups and current graphic state, see \p getEffectiveStrokingAlpha
    PDFReal getEffectiveFillingAlpha() const;

    /// Returns true, if blend mode can be set according the transparency group stack
    bool canSetBlendMode(BlendMode mode) const;

    /// Returns, if feature is turned on
    bool hasFeature(PDFRenderer::Feature feature) const { return m_features.testFlag(feature); }

    /// Multiplies the image by a stencil mask
    /// \param image Image (QImage::Format_ARGB32_Premultiplied)
    /// \param mask Mask (QImage::Format_Alpha8)
    /// \param matrix Matrix of the unit square of the mask (its first row is at the top) to the image
    static void applyStencilMask(QImage* image, QImage mask, QTransform matrix);

private:
    /// Returns current pen (implementation)
    QPen getCurrentPenImpl() const;

    /// Returns current brush (implementation)
    QBrush getCurrentBrushImpl() const;

    /// Returns the alpha, by which all the current transparency groups are painted
    PDFReal getGroupAlpha() const;

    /// Transparency group, or a tiling pattern, whose cells are a group too
    struct PDFTransparencyGroupPainterData
    {
        PDFReal alpha = 1.0;                        ///< Alpha of the group as a whole
        BlendMode blendMode = BlendMode::Normal;    ///< Blend mode of the group as a whole
    };

    void beginGroup(PDFTransparencyGroupPainterData data);
    void endGroup();

    PDFRenderer::Features m_features;
    PDFCachedItem<QPen> m_currentPen;
    PDFCachedItem<QBrush> m_currentBrush;
    std::vector<PDFTransparencyGroupPainterData> m_transparencyGroupDataStack;
};

/// Processor, which processes PDF's page commands on the QPainter. It works with QPainter
/// and with transformation matrix, which translates page points to the device points.
/// Only basic transparency is supported, advanced transparency, such as transparency groups,
/// are not supported. Painter will try to emulate them so painting will not fail completely.
class PDFPainter : public PDFPainterBase
{
    using BaseClass = PDFPainterBase;

public:
    /// Constructs new PDFPainter object, with default parameters.
    /// \param painter Painter, on which page content is drawn
    /// \param features Features of the painter
    /// \param pagePointToDevicePointMatrix Matrix, which translates page points to device points
    /// \param page Page, which will be drawn
    /// \param document Document owning the page
    /// \param fontCache Font cache
    /// \param iccProfileCache Cache of the decoded ICC profiles of the document (can be nullptr)
    /// \param cms Color management system
    /// \param optionalContentActivity Activity of optional content
    /// \param meshQualitySettings Mesh quality settings
    explicit PDFPainter(QPainter* painter,
                        PDFRenderer::Features features,
                        QTransform pagePointToDevicePointMatrix,
                        const PDFPage* page,
                        const PDFDocument* document,
                        const PDFFontCache* fontCache,
                        const PDFICCProfileCache* iccProfileCache,
                        const PDFCMS* cms,
                        const PDFOptionalContentActivity* optionalContentActivity,
                        const PDFMeshQualitySettings& meshQualitySettings);
    virtual ~PDFPainter() override;

    /// Sets the color convertor, which is applied to all colors painted by this painter.
    /// By default, no color convertor is set, so colors are painted unmodified.
    ///
    /// Jakub Melka: the convertor is intentionally set on this class and not on the base
    /// class PDFPainterBase. The other descendant of the base class, PDFPrecompiledPageGenerator,
    /// must not convert colors while generating the page - the conversion is performed
    /// afterwards, on the resulting precompiled page (see PDFPrecompiledPage::convertColors),
    /// so colors would be converted twice.
    /// \param colorConvertor Color convertor
    void setColorConvertor(const PDFColorConvertor& colorConvertor) { m_colorConvertor = colorConvertor; }

protected:
    virtual void performPathPainting(const QPainterPath& path, bool stroke, bool fill, bool text, Qt::FillRule fillRule) override;
    virtual void performClipping(const QPainterPath& path, Qt::FillRule fillRule) override;
    virtual void performClipEverything() override;
    virtual void performImagePainting(const QImage& image) override;
    virtual void performMeshPainting(const PDFMesh& mesh) override;
    virtual void performSaveGraphicState(ProcessOrder order) override;
    virtual void performRestoreGraphicState(ProcessOrder order) override;
    virtual void setWorldMatrix(const QTransform& matrix) override;
    virtual void setCompositionMode(QPainter::CompositionMode mode) override;
    virtual bool performTextCharacterDrawing(const PDFRealTextDrawInfo& info) override;
    virtual bool performPatternStencilMaskPainting(const QImage& mask) override;

private:
    QPainter* m_painter;
    PDFPainterClip m_clip;
    PDFColorConvertor m_colorConvertor;
};

/// Precompiled page contains precompiled graphic instructions of a PDF page to draw it quickly
/// on the target painter. It enables very fast drawing, because instructions are not decoded
/// and interpreted from the PDF stream, but they are just "played" on the painter.
class PDF4QTLIBCORESHARED_EXPORT PDFPrecompiledPage
{
public:
    explicit inline PDFPrecompiledPage() = default;

    inline PDFPrecompiledPage(const PDFPrecompiledPage&) = default;
    inline PDFPrecompiledPage(PDFPrecompiledPage&&) = default;
    inline PDFPrecompiledPage& operator=(const PDFPrecompiledPage&) = default;
    inline PDFPrecompiledPage& operator=(PDFPrecompiledPage&&) = default;

    enum class InstructionType
    {
        Invalid,
        DrawPath,
        DrawImage,
        DrawMesh,
        Clip,
        SaveGraphicState,
        RestoreGraphicState,
        SetWorldMatrix,
        SetCompositionMode
    };

    struct Instruction
    {
        inline Instruction() = default;
        inline Instruction(InstructionType type, size_t dataIndex) :
            type(type),
            dataIndex(dataIndex)
        {

        }

        InstructionType type = InstructionType::Invalid;
        size_t dataIndex = 0;
    };

    /// Paints page onto the painter using matrix
    /// \param painter Painter, onto which is page drawn
    /// \param cropBox Page's crop box
    /// \param pagePointToDevicePointMatrix Page point to device point transformation matrix
    /// \param features Renderer features
    /// \param opacity Opacity of page graphics
    /// \param scaledImageCache Cache of the downscaled images (it can be nullptr). The
    ///        cache is owned by the caller and it is shared between the successive
    ///        drawings, so an image drawn at the same size again is scaled only once.
    ///        The cache is not thread safe - pass nullptr, when the page is drawn
    ///        from a worker thread.
    void draw(QPainter* painter,
              const QRectF& cropBox,
              const QTransform& pagePointToDevicePointMatrix,
              PDFRenderer::Features features,
              PDFReal opacity,
              PDFScaledImageCache* scaledImageCache = nullptr) const;

    /// Redacts the page (plan of step 6 of phase 2, 5.4 with B138, B140 - B142, B152, R6-7, R6-18,
    /// Q6.11): every content in the redacted areas and outside of the kept rectangle is removed - the
    /// area is subtracted from the filled paths, from the outlines of the strokes (an open stroke
    /// stays open, B141), from the clips and from the meshes of the shadings (a triangle inside is
    /// dropped, the rest is clipped, B140); the pixels of an image in the area get the color
    /// \p imageFillColor (B138; the paper - white - without it and outside of the kept rectangle: no
    /// transparency is added to an image). Every
    /// object is tested against the parts of the region near it (B142). No fill of the areas is
    /// painted: the caller paints it in its own content stream (R6-5).
    /// \param redactPath The redacted region in the page coordinates by its fill rule (PDFRedact gives
    ///        the union of its areas, R6-7: PDFPathBoolean::uniteSubpaths)
    /// \param keptRect The content outside of it is removed too (the crop box, Q6.11); an invalid
    ///        rectangle keeps everything outside of the areas
    /// \param matrix Page point to device point matrix of the later draw
    /// \param imageFillColor Color of the redacted pixels of the images; invalid = the paper (white)
    void redact(const QPainterPath& redactPath, const QRectF& keptRect, const QTransform& matrix, QColor imageFillColor);

    /// Adds a path
    /// \param pen Pen
    /// \param brush Brush
    /// \param path Path
    /// \param isText Is the path a glyph?
    /// \param minimumFillWidth Known lower bound of the width of the filled subpaths in the space of the page
    ///        (PDFDeviceGeometry::getMinimumSubpathWidth), 0 = not known
    void addPath(QPen pen, QBrush brush, QPainterPath path, bool isText, PDFReal minimumFillWidth = 0.0);
    void addClip(QPainterPath path);
    /// \param image Image without the alpha of the graphic state
    /// \param alpha Alpha of the graphic state. It is applied, when the image is drawn, after the downscaling, which depends on the kind of the image.
    /// \param isDownscaledAlways The image was composed from a bitonal one: it is averaged on a raster device also without smooth images, as
    ///        the bitonal images are
    void addImage(QImage image, PDFReal alpha = 1.0, bool isDownscaledAlways = false);
    void addMesh(PDFMesh mesh, PDFReal alpha);
    void addSaveGraphicState() { m_instructions.emplace_back(InstructionType::SaveGraphicState, 0); }
    void addRestoreGraphicState() { m_instructions.emplace_back(InstructionType::RestoreGraphicState, 0); }
    void addSetWorldMatrix(const QTransform& matrix);
    void addSetCompositionMode(QPainter::CompositionMode compositionMode);

    /// Optimizes the drawing of the page (\p mergeClips) and its memory allocation to contain less space
    void optimize();

    /// Converts all colors
    void convertColors(const PDFColorConvertor& colorConvertor);

    /// Finalizes precompiled page
    /// \param compilingTimeNS Compiling time in nanoseconds
    /// \param errors List of rendering errors
    void finalize(qint64 compilingTimeNS, QList<PDFRenderError> errors);

    /// Returns compiling time in nanoseconds
    qint64 getCompilingTimeNS() const { return m_compilingTimeNS; }

    /// Returns a list of rendering errors
    const QList<PDFRenderError>& getErrors() const { return m_errors; }

    /// Returns true, if page is valid (i.e. has nonzero instruction count)
    bool isValid() const { return !m_instructions.empty(); }

    /// Returns memory consumption estimate
    qint64 getMemoryConsumptionEstimate() const { return m_memoryConsumptionEstimate; }

    /// Sets paper color
    void setPaperColor(QColor paperColor) { m_paperColor = paperColor; }

    PDFSnapInfo* getSnapInfo() { return &m_snapInfo; }
    const PDFSnapInfo* getSnapInfo() const { return &m_snapInfo; }

    /// Mark this precompiled page as accessed at a current time
    void markAccessed() { m_expirationTimer.start(); }

    /// Has page content expired with given timeout? This function
    /// is used together with function \p markAccessed to control
    /// cached pages expiration policy. Pages can be marked as accessed,
    /// and too old accessed pages can be removed.
    /// \sa markAccessed
    bool hasExpired(qint64 timeout) const { return m_expirationTimer.hasExpired(timeout); }

    struct GraphicPieceInfo
    {
        enum class Type
        {
            Unknown,
            Text,
            VectorGraphics,
            Image,
            Shading
        };

        bool operator<(const GraphicPieceInfo& other) const
        {
            return std::tie(type, hash) < std::tie(other.type, other.hash);
        }

        bool isText() const { return type == Type::Text; }
        bool isVectorGraphics() const { return type == Type::VectorGraphics; }
        bool isImage() const { return type == Type::Image; }
        bool isShading() const { return type == Type::Shading; }

        Type type = Type::Unknown;
        QRectF boundingRect;
        std::array<uint8_t, 64> hash = { }; ///< Hash of all data
        std::array<uint8_t, 64> imageHash = { }; ///< Hash of the image only
        QPainterPath pagePath;
    };

    using GraphicPieceInfos = std::vector<GraphicPieceInfo>;

    /// Creates information about piece of graphic in this page,
    /// for example, for comparation reasons. Parameter \p epsilon
    /// is for numerical precision - values under epsilon are considered
    /// as equal.
    /// \param mediaBox Page's media box
    /// \param epsilon Epsilon
    GraphicPieceInfos calculateGraphicPieceInfos(QRectF mediaBox,
                                                 PDFReal epsilon) const;

private:
    /// A clip, under which only one object is painted - an area filled by a color, which covers the whole clip, or has
    /// the same shape - is replaced by the filled shape of the clip. No engine then clips by a path there, and the edge
    /// is smoothed only once. Rectangles are left out, the engines clip by them fast.
    void mergeClips();

    struct PathPaintData
    {
        inline PathPaintData() = default;
        inline PathPaintData(QPen pen, QBrush brush, QPainterPath path, bool isText, PDFReal minimumFillWidth = 0.0) :
            pen(qMove(pen)),
            brush(qMove(brush)),
            path(qMove(path)),
            minimumFillWidth(minimumFillWidth),
            isText(isText)
        {

        }

        QPen pen;
        QBrush brush;
        QPainterPath path;

        /// Known lower bound of the width of the filled subpaths in the space of the page (0 = not known): the
        /// test of the thin areas is not repeated for each drawing
        PDFReal minimumFillWidth = 0.0;
        bool isText = false;
    };

    struct ClipData
    {
        inline ClipData() = default;
        inline ClipData(QPainterPath path) :
            clipPath(qMove(path))
        {

        }

        QPainterPath clipPath;
    };

    struct ImageData
    {
        inline ImageData() = default;
        inline ImageData(QImage image, PDFImageScaling::ImageType imageType, PDFReal alpha, bool isDownscaledAlways) :
            image(qMove(image)),
            imageType(imageType),
            alpha(alpha),
            isDownscaledAlways(isDownscaledAlways)
        {

        }

        QImage image;

        /// Type of the image, which selects the downscaler used, when the image is drawn
        /// at a smaller size than its own. It is determined once, when the image is added
        /// to the page, because determining it is expensive. \sa PDFImageScaling
        PDFImageScaling::ImageType imageType = PDFImageScaling::ImageType::Generic;

        /// Alpha of the graphic state, see addImage
        PDFReal alpha = 1.0;
        bool isDownscaledAlways = false;
    };

    struct MeshPaintData
    {
        inline MeshPaintData() = default;
        inline MeshPaintData(PDFMesh mesh, PDFReal alpha) :
            mesh(qMove(mesh)),
            alpha(alpha)
        {

        }

        PDFMesh mesh;
        PDFReal alpha = 1.0;
    };

    qint64 m_compilingTimeNS = 0;
    qint64 m_memoryConsumptionEstimate = 0;
    QColor m_paperColor = QColor(Qt::white);
    std::vector<Instruction> m_instructions;
    std::vector<PathPaintData> m_paths;
    std::vector<ClipData> m_clips;
    std::vector<ImageData> m_images;
    std::vector<MeshPaintData> m_meshes;
    std::vector<QTransform> m_matrices;
    std::vector<QPainter::CompositionMode> m_compositionModes;
    QList<PDFRenderError> m_errors;
    PDFSnapInfo m_snapInfo;
    QElapsedTimer m_expirationTimer;
};

/// Processor, which processes PDF's page commands and writes them to the precompiled page.
/// Precompiled page then can be used to execute these commands on QPainter.
class PDF4QTLIBCORESHARED_EXPORT PDFPrecompiledPageGenerator : public PDFPainterBase
{
    using BaseClass = PDFPainterBase;

public:
    explicit PDFPrecompiledPageGenerator(PDFPrecompiledPage* precompiledPage,
                                         PDFRenderer::Features features,
                                         const PDFPage* page,
                                         const PDFDocument* document,
                                         const PDFFontCache* fontCache,
                                         const PDFICCProfileCache* iccProfileCache,
                                         const PDFCMS* cms,
                                         const PDFOptionalContentActivity* optionalContentActivity,
                                         const PDFMeshQualitySettings& meshQualitySettings);

protected:
    virtual void performPathPainting(const QPainterPath& path, bool stroke, bool fill, bool text, Qt::FillRule fillRule) override;
    virtual void performClipping(const QPainterPath& path, Qt::FillRule fillRule) override;
    virtual void performClipEverything() override;
    virtual void performImagePainting(const QImage& image) override;
    virtual void performMeshPainting(const PDFMesh& mesh) override;
    virtual void performSaveGraphicState(ProcessOrder order) override;
    virtual void performRestoreGraphicState(ProcessOrder order) override;
    virtual void setWorldMatrix(const QTransform& matrix) override;
    virtual void setCompositionMode(QPainter::CompositionMode mode) override;
    virtual bool performPatternStencilMaskPainting(const QImage& mask) override;

    /// The page is compiled before its zoom is known, a pixel is a half of a point for the shapes painted by a pattern
    virtual PDFReal getPixelSize() const override { return 0.5; }

private:
    /// The image of a pattern under a stencil mask has whole multiples of the size of the mask up to this size of its
    /// longer side, so the pattern is not coarser than the mask
    static constexpr int MINIMUM_PATTERN_IMAGE_SIZE = 1024;

    /// Most pixels of this image along a side of one sample of the mask (the grid of the pixels is exact in PDFReal)
    static constexpr PDFReal MAXIMUM_PATTERN_IMAGE_FACTOR = 1.0e9;

    /// Most pixels of this image; it is smaller than a larger mask
    static constexpr PDFReal MAXIMUM_PATTERN_IMAGE_PIXELS = 16.0 * 1024.0 * 1024.0;

    /// Most pixels of all these images of one page (a hostile document paints a small mask many times)
    static constexpr PDFReal MAXIMUM_PATTERN_IMAGE_TOTAL_PIXELS = 128.0 * 1024.0 * 1024.0;

    PDFPrecompiledPage* m_precompiledPage;
    PDFReal m_patternImagePixels = 0.0;     ///< Pixels of the images of patterns under stencil masks so far
};

}   // namespace pdf

#endif // PDFPAINTER_H
