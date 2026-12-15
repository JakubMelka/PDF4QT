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

#ifndef PDFPAGECONTENTEDITORPROCESSOR_H
#define PDFPAGECONTENTEDITORPROCESSOR_H

#include "pdfpagecontentprocessor.h"

#include <map>
#include <QPolygonF>
#include <memory>
#include <functional>

class QPainter;
class QXmlStreamReader;

namespace pdf
{

class PDFMesh;
class PDFColorConvertor;
class PDFEditedPageContentElementPath;
class PDFEditedPageContentElementText;
class PDFEditedPageContentElementImage;
class PDFEditedPageContentElementShading;

struct PDFEditedPageContentTransparencyGroup;
using PDFEditedPageContentTransparencyGroupPointer = std::shared_ptr<const PDFEditedPageContentTransparencyGroup>;

/// Transparency group, which is composed onto its backdrop with a blend mode
/// or a constant alpha, or which is isolated or knockout, or which has its own
/// blending color space (the colors are converted into it). Such group can't be
/// flattened into the page - the blend mode (or the alpha) can't be applied to each
/// object of the group separately, because the objects of the group are composed
/// with each other first, and the isolation (knockout) changes, how the objects
/// are composed. So the elements of the group refer to it and the group is written
/// back as a form XObject. Elements of the same group refer to the same object.
struct PDFEditedPageContentTransparencyGroup
{
    PDFEditedPageContentTransparencyGroupPointer parent; ///< Enclosing transparency group (or null)
    BlendMode blendMode = BlendMode::Normal;
    PDFReal alphaFilling = 1.0;
    PDFReal alphaStroking = 1.0;
    bool isolated = false;
    bool knockout = false;
    PDFObject colorSpaceObject; ///< Blending color space of the group, valid in the page resources (or null)
};

class PDF4QTLIBCORESHARED_EXPORT PDFEditedPageContentElement
{
public:
    PDFEditedPageContentElement() = default;
    PDFEditedPageContentElement(PDFPageContentProcessorState state, QTransform transform);
    virtual ~PDFEditedPageContentElement() = default;

    enum class Type
    {
        Path,
        Text,
        Image,
        Shading
    };

    virtual Type getType() const = 0;
    virtual PDFEditedPageContentElement* clone() const = 0;

    virtual PDFEditedPageContentElementPath* asPath() { return nullptr; }
    virtual const PDFEditedPageContentElementPath* asPath() const { return nullptr; }

    virtual PDFEditedPageContentElementText* asText() { return nullptr; }
    virtual const PDFEditedPageContentElementText* asText() const { return nullptr; }

    virtual PDFEditedPageContentElementImage* asImage() { return nullptr; }
    virtual const PDFEditedPageContentElementImage* asImage() const { return nullptr; }

    virtual PDFEditedPageContentElementShading* asShading() { return nullptr; }
    virtual const PDFEditedPageContentElementShading* asShading() const { return nullptr; }

    const PDFPageContentProcessorState& getState() const;
    void setState(const PDFPageContentProcessorState& newState);

    virtual QRectF getBoundingBox() const = 0;

    /// Returns true, if the point (in page coordinates) lies on the visible
    /// part of the element: on its characters, on its stroke or in its fill.
    /// The bounding box is not used for this - a large block of text covers
    /// a lot of the page, but only its characters can be hit.
    /// \param point Point in page coordinates
    /// \param tolerance Tolerance in page coordinates
    virtual bool isHit(const QPointF& point, PDFReal tolerance) const;

    QTransform getTransform() const;
    void setTransform(const QTransform& newTransform);

    /// Returns the clip path of the element. The clip path is expressed
    /// in the element coordinate space (i.e. it is applied after the element
    /// transformation), so it follows the element when the element is moved
    /// or transformed. An empty path means that the element is not clipped.
    const QPainterPath& getClipPath() const;

    /// Sets the clip path of the element, in the element coordinate space.
    /// \param clipPath Clip path (an empty path means no clipping)
    void setClipPath(const QPainterPath& clipPath);

    /// Returns the innermost transparency group, which contains the element
    /// (null, if the element is painted directly onto the page)
    const PDFEditedPageContentTransparencyGroupPointer& getTransparencyGroup() const;
    void setTransparencyGroup(const PDFEditedPageContentTransparencyGroupPointer& transparencyGroup);

protected:
    PDFPageContentProcessorState m_state;
    QTransform m_transform;
    QPainterPath m_clipPath;
    PDFEditedPageContentTransparencyGroupPointer m_transparencyGroup;
};

class PDF4QTLIBCORESHARED_EXPORT PDFEditedPageContentElementPath : public PDFEditedPageContentElement
{
public:
    PDFEditedPageContentElementPath(PDFPageContentProcessorState state,
                                    QPainterPath path,
                                    bool strokePath,
                                    bool fillPath,
                                    QTransform transform);
    virtual ~PDFEditedPageContentElementPath() = default;

    virtual Type getType() const override;
    virtual PDFEditedPageContentElementPath* clone() const override;
    virtual PDFEditedPageContentElementPath* asPath() override { return this; }
    virtual const PDFEditedPageContentElementPath* asPath() const override { return this; }
    virtual QRectF getBoundingBox() const override;
    virtual bool isHit(const QPointF& point, PDFReal tolerance) const override;

    QPainterPath getPath() const;
    void setPath(QPainterPath newPath);

    bool getStrokePath() const;
    void setStrokePath(bool newStrokePath);

    bool getFillPath() const;
    void setFillPath(bool newFillPath);

private:
    QPainterPath m_path;
    bool m_strokePath;
    bool m_fillPath;
};

class PDF4QTLIBCORESHARED_EXPORT PDFEditedPageContentElementImage : public PDFEditedPageContentElement
{
public:
    PDFEditedPageContentElementImage(PDFPageContentProcessorState state,
                                     PDFObject imageObject,
                                     QImage image,
                                     QTransform transform);
    virtual ~PDFEditedPageContentElementImage() = default;

    virtual Type getType() const override;
    virtual PDFEditedPageContentElementImage* clone() const override;
    virtual PDFEditedPageContentElementImage* asImage() override { return this; }
    virtual const PDFEditedPageContentElementImage* asImage() const override { return this; }
    virtual QRectF getBoundingBox() const override;

    PDFObject getImageObject() const;
    void setImageObject(const PDFObject& newImageObject);

    QImage getImage() const;
    void setImage(const QImage& newImage);

private:
    PDFObject m_imageObject;
    QImage m_image;
};

/// Shading painted by the 'sh' operator. The shading is written back into
/// the content stream using its shading object, the mesh is used only
/// to display the shading in the editor.
class PDF4QTLIBCORESHARED_EXPORT PDFEditedPageContentElementShading : public PDFEditedPageContentElement
{
public:
    /// Creates shading element
    /// \param state Graphic state, with which the shading is painted
    /// \param shadingObject Shading object (from the shading resource dictionary)
    /// \param area Area covered by the shading, in the element coordinate space
    /// \param mesh Mesh of the shading, in the element coordinate space
    /// \param transform Transformation matrix (maps the shading space to the page space)
    PDFEditedPageContentElementShading(PDFPageContentProcessorState state,
                                       PDFObject shadingObject,
                                       QPainterPath area,
                                       std::shared_ptr<const PDFMesh> mesh,
                                       QTransform transform);
    virtual ~PDFEditedPageContentElementShading() = default;

    virtual Type getType() const override;
    virtual PDFEditedPageContentElementShading* clone() const override;
    virtual PDFEditedPageContentElementShading* asShading() override { return this; }
    virtual const PDFEditedPageContentElementShading* asShading() const override { return this; }
    virtual QRectF getBoundingBox() const override;

    const PDFObject& getShadingObject() const;
    const QPainterPath& getArea() const;

    /// Paints the shading mesh. Painter transformation must map
    /// the element coordinate space to the device space.
    /// \param painter Painter
    /// \param convertor Color convertor
    void paint(QPainter* painter, const PDFColorConvertor& convertor) const;

private:
    PDFObject m_shadingObject;
    QPainterPath m_area;
    std::shared_ptr<const PDFMesh> m_mesh;
};

class PDF4QTLIBCORESHARED_EXPORT PDFEditedPageContentElementText : public PDFEditedPageContentElement
{
public:

    struct Item
    {
        bool isUpdateGraphicState = false;
        bool isText = false;
        TextSequence textSequence;

        PDFPageContentProcessorState state;
    };

    /// Font used by the text element. The key identifies the font uniquely
    /// in the text element and it is used by the font command of the text
    /// items. It is the name of the font in the resource dictionary of the
    /// content stream, in which the font was selected (the name can denote
    /// a different font in the page resources, if it was a form XObject).
    struct FontResource
    {
        QByteArray key;
        PDFFontPointer font;
        PDFObject fontObject; ///< Font object from the resource dictionary (null, if unknown)
    };

    PDFEditedPageContentElementText(PDFPageContentProcessorState state, QTransform transform);
    PDFEditedPageContentElementText(PDFPageContentProcessorState state,
                                    std::vector<Item> items,
                                    QPainterPath textPath,
                                    QTransform transform,
                                    QString itemsAsText);
    virtual ~PDFEditedPageContentElementText() = default;

    virtual Type getType() const override;
    virtual PDFEditedPageContentElementText* clone() const override;
    virtual PDFEditedPageContentElementText* asText() override { return this; }
    virtual const PDFEditedPageContentElementText* asText() const override { return this; }
    virtual QRectF getBoundingBox() const override;
    virtual bool isHit(const QPointF& point, PDFReal tolerance) const override;

    void addItem(Item item);
    const std::vector<Item>& getItems() const;
    void setItems(const std::vector<Item>& newItems);

    bool isEmpty() const { return m_items.empty(); }

    QPainterPath getTextPath() const;
    void setTextPath(QPainterPath newTextPath);

    /// Adds font used by the text element. If the font is already present,
    /// its key is returned. Otherwise the font is added under the given key,
    /// or under a modified key, if the key is already used by another font.
    /// \param font Font
    /// \param fontObject Font object from the resource dictionary (can be null)
    /// \param key Preferred key (name of the font in the resource dictionary)
    /// \returns Key of the font
    QByteArray addFontResource(const PDFFontPointer& font, const PDFObject& fontObject, const QByteArray& key);

    const std::vector<FontResource>& getFontResources() const;
    void setFontResources(const std::vector<FontResource>& fontResources);

    /// Returns font resources of a text processed in the source document, which
    /// can be used by a text written into the target document. Font objects, which
    /// are not the same in the target document, including the objects they refer to
    /// (for example font objects created only in the source document), are removed.
    /// Such a font is then selected by its key, or it is replaced by a fallback font.
    /// \param fontResources Font resources of the text in the source document
    /// \param sourceDocument Source document
    /// \param targetDocument Target document
    static std::vector<FontResource> getFontResourcesValidInDocument(const std::vector<FontResource>& fontResources,
                                                                     const PDFDocument* sourceDocument,
                                                                     const PDFDocument* targetDocument);

    /// Returns key of the font in the text element. If the font
    /// is not found, the font identifier is returned.
    /// \param font Font
    QByteArray getFontResourceKey(const PDFFont* font) const;

    /// Creates the text representation of the text items
    /// \param initialState Graphic state at the beginning of the text object
    /// \param items Text items
    /// \param getFontKey Returns the key of the font used by the font command
    static QString createItemsAsText(const PDFPageContentProcessorState& initialState,
                                     const std::vector<Item>& items,
                                     const std::function<QByteArray(const PDFFont*)>& getFontKey);

    QString getItemsAsText() const;
    void setItemsAsText(const QString& newItemsAsText);

    void optimize();

    /// Geometry of a character shown by the text element
    struct CharacterGeometry
    {
        size_t itemIndex = 0;       ///< Index of the text item, which shows the character
        size_t sequenceIndex = 0;   ///< Index of the character in the text sequence of the item
        QChar character;            ///< Unicode character
        QTransform matrix;          ///< Transformation from the character space to the element space
        PDFReal advance = 0.0;      ///< Advance of the character (character space)
        PDFReal fontSize = 0.0;     ///< Font size (character space)
    };

    /// Run of characters lying on a single line, which can be edited as a plain
    /// text. The run is a part of the items as text, which is replaced by the
    /// edited text, so the rest of the text element is kept untouched.
    struct TextRun
    {
        QString text;               ///< Text of the run
        int markupStart = 0;        ///< Start of the run in the items as text
        int markupEnd = 0;          ///< End of the run in the items as text (exclusive)
        QPolygonF boundingPolygon;  ///< Bounding quadrilateral of the run (element space)
        QTransform matrix;          ///< Character space to element space of the first character
        PDFReal fontSize = 0.0;     ///< Font size (character space)

        bool isValid() const { return markupEnd > markupStart; }
    };

    void addCharacterGeometry(CharacterGeometry geometry);
    const std::vector<CharacterGeometry>& getCharacterGeometries() const;
    void setCharacterGeometries(std::vector<CharacterGeometry> characterGeometries);

    /// Finds the run of characters of a single line under the point. Returns an
    /// invalid run, if there is no such run, or if the items as text were
    /// modified, so they do not correspond to the text items anymore.
    /// \param point Point in the element space
    TextRun findTextRun(const QPointF& point) const;

    /// Returns the items as text, in which the run is replaced by the text
    /// \param run Run found by \p findTextRun
    /// \param text New text of the run
    QString replaceTextRun(const TextRun& run, const QString& text) const;

    /// Returns the bounding rectangle of all characters (in element space),
    /// including the characters of the Type 3 fonts, which have no text path.
    QRectF getCharactersBoundingRect() const;

private:
    /// Creates the items as text and the ranges of the characters in it.
    /// The key of the range is the item index and the sequence index.
    static QString createItemsAsTextImpl(const PDFPageContentProcessorState& initialState,
                                         const std::vector<Item>& items,
                                         const std::function<QByteArray(const PDFFont*)>& getFontKey,
                                         std::map<std::pair<size_t, size_t>, std::pair<int, int>>* characterRanges);

    std::vector<Item> m_items;
    QPainterPath m_textPath;
    QString m_itemsAsText;
    std::vector<FontResource> m_fontResources;
    std::vector<CharacterGeometry> m_characterGeometries;
};

class PDF4QTLIBCORESHARED_EXPORT PDFEditedPageContent
{
public:
    PDFEditedPageContent() = default;
    PDFEditedPageContent(const PDFEditedPageContent&) = delete;
    PDFEditedPageContent(PDFEditedPageContent&&) = default;

    PDFEditedPageContent& operator=(const PDFEditedPageContent&) = delete;
    PDFEditedPageContent& operator=(PDFEditedPageContent&&) = default;

    static QString getOperatorToString(PDFPageContentProcessor::Operator operatorValue);
    static QString getOperandName(PDFPageContentProcessor::Operator operatorValue, int operandIndex);

    void addContentPath(PDFPageContentProcessorState state, QPainterPath path, bool strokePath, bool fillPath);
    void addContentImage(PDFPageContentProcessorState state, PDFObject imageObject, QImage image);
    void addContentElement(std::unique_ptr<PDFEditedPageContentElement> element);

    std::size_t getElementCount() const { return m_contentElements.size(); }
    PDFEditedPageContentElement* getElement(size_t index) const { return m_contentElements.at(index).get(); }

    PDFEditedPageContentElement* getBackElement() const;

    PDFDictionaryBuilder getFontDictionary() const;
    void setFontDictionary(const PDFDictionary& newFontDictionary);

    PDFDictionaryBuilder getXObjectDictionary() const;
    void setXObjectDictionary(const PDFDictionary& newXobjectDictionary);

    PDFDictionaryBuilder getGraphicStateDictionary() const;
    void setGraphicStateDictionary(const PDFDictionary& newGraphicStateDictionary);

    PDFDictionaryBuilder getShadingDictionary() const;
    void setShadingDictionary(const PDFDictionary& newShadingDictionary);

private:
    std::vector<std::unique_ptr<PDFEditedPageContentElement>> m_contentElements;
    PDFDictionaryBuilder m_fontDictionary;
    PDFDictionaryBuilder m_xobjectDictionary;
    PDFDictionaryBuilder m_graphicStateDictionary;
    PDFDictionaryBuilder m_shadingDictionary;
};

class PDF4QTLIBCORESHARED_EXPORT PDFPageContentEditorProcessor : public PDFPageContentProcessor
{
    using BaseClass = PDFPageContentProcessor;

public:
    PDFPageContentEditorProcessor(const PDFPage* page,
                                  const PDFDocument* document,
                                  const PDFFontCache* fontCache,
                                  const PDFICCProfileCache* iccProfileCache,
                                  const PDFCMS* CMS,
                                  const PDFOptionalContentActivity* optionalContentActivity,
                                  QTransform pagePointToDevicePointMatrix,
                                  const PDFMeshQualitySettings& meshQualitySettings);

    const PDFEditedPageContent& getEditedPageContent() const;
    PDFEditedPageContent takeEditedPageContent();

protected:
    virtual void performInterceptInstruction(Operator currentOperator, ProcessOrder processOrder, const QByteArray& operatorAsText) override;
    virtual void performPathPainting(const QPainterPath& path, bool stroke, bool fill, bool text, Qt::FillRule fillRule) override;
    virtual bool performPathPaintingUsingShading(const QPainterPath& path, bool stroke, bool fill, const PDFShadingPattern* shadingPattern) override;
    virtual bool isContentKindSuppressed(ContentKind kind) const override;
    virtual bool isTilingPatternProcessingAllowed(PDFInteger tileCount) const override;
    virtual bool performOriginalImagePainting(const PDFImage& image, const PDFStream* stream, PDFObjectReference reference) override;
    virtual void performImagePainting(const QImage& image) override;
    virtual void performClipping(const QPainterPath& path, Qt::FillRule fillRule) override;
    virtual void performSaveGraphicState(ProcessOrder order) override;
    virtual void performRestoreGraphicState(ProcessOrder order) override;
    virtual void performUpdateGraphicsState(const PDFPageContentProcessorState& state) override;
    virtual void performProcessTextSequence(const TextSequence& textSequence, ProcessOrder order) override;
    virtual void performOutputCharacter(const PDFTextCharacterInfo& info) override;
    virtual void performBeginTransparencyGroup(ProcessOrder order, const PDFTransparencyGroup& transparencyGroup) override;
    virtual void performEndTransparencyGroup(ProcessOrder order, const PDFTransparencyGroup& transparencyGroup) override;

private:
    /// Maximum number of tiles of a tiling pattern, which is decomposed into
    /// the edited content elements. Patterns with more tiles are not painted.
    static constexpr PDFInteger MAXIMUM_TILING_PATTERN_TILE_COUNT = 512;

    /// Font selected by the font operator, with its object and name
    /// from the resource dictionary, in which the font was found.
    struct FontResourceInfo
    {
        PDFFontPointer font;
        QByteArray name;
        PDFObject fontObject;
    };

    /// Returns the current clip path mapped into the coordinate space
    /// of an element with the given transformation matrix. If the element
    /// is not clipped (or the matrix is not invertible, in which case
    /// the element is degenerate and not visible anyway), an empty path
    /// is returned.
    /// \param elementTransform Element transformation matrix
    QPainterPath getCurrentClipPathInElementSpace(const QTransform& elementTransform) const;

    /// Returns the innermost transparency group being processed, which can't
    /// be flattened into the page (or null, if there is no such group)
    PDFEditedPageContentTransparencyGroupPointer getCurrentTransparencyGroup() const;

    /// Returns the shading object, which can be painted from the page content stream.
    /// Names of the color space resources in the color space of the shading (including
    /// the color spaces, on which it depends, such as the alternate color space of the
    /// separation) are replaced by the color space objects from the current resources
    /// (the shading can be painted by a form XObject, whose resources differ from the
    /// page resources).
    /// \param shadingObject Shading object from the current shading resource dictionary
    PDFObject getShadingObjectWithResolvedColorSpace(const PDFObject& shadingObject) const;

    /// Adds fonts used by the text element (the initial font and the fonts
    /// selected by the text items) into the font resources of the element.
    /// \param textElement Text element
    void registerFontResources(PDFEditedPageContentElementText* textElement) const;

    PDFEditedPageContent m_content;

    /// Stack of clip paths. The paths are stored in the page coordinate
    /// space (each clip path is mapped by the current transformation matrix
    /// at the time of the clip operation). An empty path means no clipping.
    std::stack<QPainterPath> m_clippingPaths;

    std::unique_ptr<PDFEditedPageContentElementText> m_contentElementText;
    QPainterPath m_textPath;

    /// Sequence indices of the characters of the current text item, which
    /// are not output yet (in the reverse order, the next one is the last)
    std::vector<size_t> m_pendingCharacterSequenceIndices;
    size_t m_pendingCharacterItemIndex = 0; ///< Index of the text item, whose characters are output

    /// Fonts selected by the font operator. The font pointer is held,
    /// so the address of the font can't be reused by another font.
    std::map<const PDFFont*, FontResourceInfo> m_fontResources;

    /// Text font before the currently processed operator
    PDFFontPointer m_textFontBeforeOperator;

    /// Stack of the transparency groups being processed. Each item is the innermost
    /// group, which can't be flattened, at the corresponding nesting level (groups,
    /// which can be flattened, repeat the item of the enclosing group).
    std::vector<PDFEditedPageContentTransparencyGroupPointer> m_transparencyGroups;

    /// Shading object painted by the currently processed 'sh' operator
    PDFObject m_shadingObject;

    /// Graphic state of the element painted by the currently processed 'sh'
    /// operator (before the fill color space is changed by the operator)
    PDFPageContentProcessorState m_shadingState;

    /// Is the 'sh' operator being processed?
    bool m_isShadingOperatorActive = false;
};

}   // namespace pdf

#endif // PDFPAGECONTENTEDITORPROCESSOR_H
