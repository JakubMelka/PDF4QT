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

#ifndef PDFRASTERSCENERECORDER_H
#define PDFRASTERSCENERECORDER_H

#include "pdfglobal.h"
#include "pdfoperationcontrol.h"
#include "pdfpagecontentprocessor.h"
#include "pdfrasterscene.h"

#include <QByteArray>
#include <QList>

#include <array>
#include <map>
#include <memory>
#include <unordered_map>
#include <vector>

namespace pdf
{

/// Limits of a scene (roadmap/transparency-renderer-speed.md, 5.12). Over the limits of the counts and of the memory, the recording stops
/// with a rendering error, and the scene has everything recorded so far.
struct PDFRasterSceneLimits
{
    int maximumDepth = 64;                              ///< Groups, soft masks and cells inside of each other, the page is 1. Deeper ones are left out.
    size_t maximumItemCount = 5'000'000;                ///< Items of all groups; also the clips and the soft masks, each of them alone
    size_t maximumPointCount = 100'000'000;             ///< Points of the paths and the glyphs of the runs
    size_t maximumOperatorCount = 200'000'000;          ///< Executed operators: a content can multiply itself without painting anything
    size_t maximumMemory = size_t(1024) * 1024 * 1024;  ///< Estimate in bytes, with the samples of the images
};

/// Records the content of a page to PDFRasterScene. Nothing is drawn.
///
/// The function \p record records one page. If something else belongs to the page too (an appearance stream of an annotation), then
/// create the recorder, call processContents, for each appearance stream processForm, and finally \p finish. The scene holds the color spaces,
/// patterns and images, which are independent of the recorder, but the document has to live as long as the scene.
class PDF4QTLIBCORESHARED_EXPORT PDFRasterSceneRecorder : public PDFPageContentProcessor
{
    using BaseClass = PDFPageContentProcessor;

public:
    /// \param page Page
    /// \param document Document
    /// \param fontCache Font cache
    /// \param iccProfileCache Cache of the decoded ICC profiles (can be nullptr)
    /// \param cms Color management system
    /// \param optionalContentActivity Optional content activity (can be nullptr)
    /// \param operationControl Cancels the recording (can be nullptr). Do not call setOperationControl.
    /// \param limits Limits
    explicit PDFRasterSceneRecorder(const PDFPage* page,
                                    const PDFDocument* document,
                                    const PDFFontCache* fontCache,
                                    const PDFICCProfileCache* iccProfileCache,
                                    const PDFCMS* cms,
                                    const PDFOptionalContentActivity* optionalContentActivity,
                                    const PDFOperationControl* operationControl,
                                    const PDFRasterSceneLimits& limits);
    virtual ~PDFRasterSceneRecorder() override;

    /// Everything, what the recorder and the processor leave out because of its nesting, is reported once
    virtual void reportRenderErrorOnce(RenderErrorType type, QString message) override;

    /// Records the page
    /// \param errors Rendering errors of the page are added here (can be nullptr)
    /// \returns The scene, or nullptr, if the recording was canceled by \p operationControl
    static PDFRasterScenePointer record(const PDFPage* page,
                                        const PDFDocument* document,
                                        const PDFFontCache* fontCache,
                                        const PDFICCProfileCache* iccProfileCache,
                                        const PDFCMS* cms,
                                        const PDFOptionalContentActivity* optionalContentActivity,
                                        const PDFOperationControl* operationControl,
                                        QList<PDFRenderError>* errors,
                                        const PDFRasterSceneLimits& limits = PDFRasterSceneLimits());

    /// Ends the recording and returns the scene, or nullptr, if it was canceled. The recorder cannot be used any more.
    /// \param errors All rendering errors since the beginning are added here (can be nullptr)
    PDFRasterScenePointer finish(QList<PDFRenderError>* errors);

protected:
    virtual bool isPatternPaintedByDescendant() const override { return true; }
    virtual void performPathPainting(const QPainterPath& path, bool stroke, bool fill, bool text, Qt::FillRule fillRule) override;
    virtual bool performGlyphPainting(const PDFGlyphOutline& outline, const QTransform& matrix, bool fill, bool stroke, bool clip) override;
    virtual bool performShadingPainting(const std::shared_ptr<PDFPattern>& pattern, PDFObjectReference reference) override;
    virtual bool isOriginalImageRequired(const PDFStream* stream, PDFObjectReference reference) override;
    virtual bool performOriginalImagePainting(const PDFImage& image, const PDFStream* stream, PDFObjectReference reference) override;
    virtual void performClipping(const QPainterPath& path, Qt::FillRule fillRule) override;
    virtual void performClipEverything() override;
    virtual void performUpdateGraphicsState(const PDFPageContentProcessorState& state) override;
    virtual void performSaveGraphicState(ProcessOrder order) override;
    virtual void performRestoreGraphicState(ProcessOrder order) override;
    virtual void performBeginTransparencyGroup(ProcessOrder order, const PDFTransparencyGroup& transparencyGroup) override;
    virtual void performEndTransparencyGroup(ProcessOrder order, const PDFTransparencyGroup& transparencyGroup) override;
    virtual void performTextBegin(ProcessOrder order) override;
    virtual void performTextEnd(ProcessOrder order) override;
    virtual void performType3GlyphBegin(const PDFType3Font* font, unsigned int code, const QByteArray& content) override;
    virtual void performType3GlyphEnd() override;
    virtual void performInterceptInstruction(Operator currentOperator, ProcessOrder processOrder, const QByteArray& operatorAsText) override;

private:
    /// Stops the processing by the user, or when a limit is exceeded
    class Control : public PDFOperationControl
    {
    public:
        virtual bool isOperationCanceled() const override { return isStopped || PDFOperationControl::isOperationCanceled(operationControl); }

        const PDFOperationControl* operationControl = nullptr;
        bool isStopped = false;     ///< A limit has been exceeded
    };

    /// What is saved and restored together with the graphic state
    struct State
    {
        int clip = 0;
        int softMask = -1;
    };

    /// Something being recorded, whose items are collected: a group, a text object or a glyph of a Type 3 font
    struct Level
    {
        enum class Type
        {
            Group,
            Text,
            Glyph
        };

        Type type = Type::Group;
        PDFRasterGroup group;
        int height = 1;                         ///< Largest number of the groups inside of each other, with this one
        PDFRasterItem item;                     ///< Group, Glyph: item, which paints the group into the parent
        std::vector<PDFRasterGlyph> clipGlyphs; ///< Text: the clip at the end of the text object, from the outline to the page
        bool isClipInvalid = false;             ///< Text: the place of a glyph of the clip is not known (it is not finite)
        bool isEnded = false;                   ///< Text: the operator ET has been inside of a deeper level
        bool isDiscarded = false;               ///< The level is too deep, nothing is recorded
    };

    /// Soft mask being recorded
    struct MaskContext
    {
        const PDFStream* form = nullptr;
        PDFPageContentProcessorState initialState;
        bool isColorInherited = false;          ///< Something is painted by the color of the initial state
    };

    /// Recorded object of the scene, which can be used again
    struct CacheItem
    {
        int index = -1;
        bool isColorInherited = false;          ///< Soft mask: it is valid only for the same colors
        int height = 0;                         ///< Largest number of the groups inside of each other
        bool isIncomplete = false;              ///< Something inside has been left out, because it was nested too deeply (or in itself)
        size_t levelCount = 0;                  ///< Incomplete: the number of the levels, where it has been recorded
        std::array<size_t, 3> nestingCounts{ }; ///< Incomplete: the nesting of the contents, where it has been recorded
        PDFFontPointer font;                    ///< The addresses of these objects are in the key
        std::vector<PDFColorSpacePointer> colorSpaces;
    };
    using Cache = std::map<QByteArray, CacheItem>;
    using NestedCache = std::multimap<QByteArray, CacheItem>;   ///< One object can be there more times, incomplete from several places

    /// Reports the error and stops the processing
    void stop(const QString& message);

    /// Counts the memory of a new part of the scene
    /// \returns false, if the recording is stopped
    bool allocate(size_t memory);

    /// Counts new points or glyphs
    bool allocatePoints(size_t count, size_t memory);

    bool isStopped() const { return m_control.isStopped; }

    void pushLevel(Level level);

    /// Ends the text objects at the top, which are not ended (the last ET is missing, or it was in another content)
    void closeTextLevels();

    /// Ends the text object at the top
    void closeTextLevel();

    /// Ends the text objects, whose ET has come already
    void closeEndedTextLevels();

    /// Ends the group at the top, stores it and returns its index
    int closeGroupLevel();

    /// Adds the item to the current level
    /// \param item Item
    void addItem(PDFRasterItem item);

    /// Number of the levels of groups inside of the item
    int getItemHeight(const PDFRasterItem& item) const;

    /// State of the graphic state, clip and soft mask
    PDFRasterState createState() const;

    /// Item with the current state and matrix
    PDFRasterItem createItem(PDFRasterItem::Type type) const;

    /// Paint by the current color; patterns are recorded
    PDFRasterPaint createPaint(bool isStroke);
    PDFRasterStroke createStroke(bool isFilledToo) const;

    /// Is nothing painted now?
    bool isPaintingIgnored() const;

    /// Paints the glyphs or the path by the current colors
    /// \returns false, if nothing is painted
    bool setPaints(PDFRasterItem* item, bool isStroked, bool isFilled);

    PDFRasterGeometryPointer createGeometry(const QPainterPath& path, Qt::FillRule fillRule);
    PDFRasterGeometryPointer getGlyphGeometry(const PDFGlyphOutline& outline);

    /// Clips the current clip by the node, its parent is set
    void clipBy(PDFRasterClipNode node);

    /// Adds the node to the tree, or finds the same one
    int addClip(PDFRasterClipNode node);

    /// Returns the clip \p clip, whose chain ends in the node \p parent in place of the root
    int moveClip(int clip, int parent);

    /// Removes the clips, which are not used
    void removeUnusedClips();

    int getSoftMask(const PDFPageContentProcessorState& state);
    int recordSoftMask(const PDFPageContentProcessorState& state, const PDFStream* form, bool* isColorInherited);
    int getTiling(const PDFPatternColorSpace* colorSpace, const PDFColorSpacePointer& colorSpacePointer, PDFObjectReference reference, const PDFPatternSource& source);
    int getCell(const PDFPatternColorSpace* colorSpace, const PDFColorSpacePointer& colorSpacePointer, PDFObjectReference reference, const PDFPatternSource& source);
    int getShading(const PDFColorSpacePointer& colorSpacePointer, PDFObjectReference reference, const PDFPatternSource& source);
    int addShading(PDFRasterShading shading, PDFObjectReference reference, const PDFDictionary* colorSpaceDictionary);

    /// Finds the recorded object. One, which is too high for the current level, is not found, so it is recorded again and only its innermost
    /// groups are left out. An incomplete one is not found in a shallower place, where more of it can fit. (What is left out, because
    /// an object uses itself, does not depend on the nesting; such a document is invalid and it is not recorded again.)
    /// \returns The object, or nullptr, if it has to be recorded
    const CacheItem* findCacheItem(const NestedCache& cache, const QByteArray& key);

    /// Remembers the recorded object
    /// \param leftOutCount Value of m_leftOutCount before the object was recorded
    void addCacheItem(NestedCache* cache, const QByteArray& key, CacheItem item, size_t leftOutCount);

    /// Paints the image of the scene by the current state
    void paintImage(int imageIndex);
    QByteArray getImageKey(PDFObjectReference reference) const;

    /// The current colors are used: is any of them inherited by the soft mask being recorded?
    void checkInheritedColor(const PDFPageContentProcessorState& state, bool isFill, bool isStroke);

    /// The dictionaries in effect, for the contents without resources
    QByteArray getResourcesKey() const;

    std::shared_ptr<PDFRasterScene> m_scene;
    PDFRasterSceneLimits m_limits;
    Control m_control;

    State m_state;
    std::vector<State> m_stateStack;
    bool m_isStateRestored = false;             ///< The graphic state is being restored, m_state is restored already
    bool m_isGlyphRunValid = false;             ///< The last item is a run of glyphs, and nothing of its paint and state has changed since

    std::vector<Level> m_levels;                ///< The first one is the page
    std::vector<int> m_groupHeights;            ///< Level::height of the groups of the scene
    std::vector<MaskContext> m_maskStack;

    NestedCache m_softMasks;
    NestedCache m_cells;
    Cache m_tilings;
    Cache m_shadings;
    Cache m_images;
    std::unordered_multimap<size_t, int> m_stencilMasks;    ///< Hash of the samples of an inline stencil mask -> image
    std::unordered_multimap<size_t, int> m_clips;           ///< Hash of the clip -> clip
    std::unordered_map<quint64, PDFRasterGeometryPointer> m_glyphs;
    int m_clipEverything = -1;

    size_t m_leftOutCount = 0;                  ///< How many times something could be left out (reportRenderErrorOnce)
    size_t m_operatorCount = 0;
    size_t m_pointCount = 0;
    size_t m_memory = 0;
};

}   // namespace pdf

#endif // PDFRASTERSCENERECORDER_H
