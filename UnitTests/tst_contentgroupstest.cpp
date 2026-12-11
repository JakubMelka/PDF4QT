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

// Edit Content, stage E4, package P43 (forms, groups, patterns, shading), the core: the shared content and the unique
// copy of a form, the transparency groups (pdfcontentgroups.*), the model and the writer of a shading
// (pdfshadingwriter.*), the commands MakeFormUnique, SetTransparencyGroup, MakeTransparencyGroup, SetPatternFill and
// EditShading (pdfcontentcommands_groups.*). The rows are the ones the heads of those three headers name - the rows
// "shading of type 2 and 3; a new shading" of zadani_overeni.md chapter 8 belong to this program (the plan put them
// to UnitTestsContentColor; the shading is of package P43). The expected contents and values are worked out by hand
// in those heads and below, from ISO 32000-2 (8.7.3 patterns, 8.6.8 the color operators).

#include <QtTest>

#include "contenttestdocuments.h"

#include "pdfcontentcolor.h"
#include "pdfcontentcommands.h"
#include "pdfcontentcommands_color.h"
#include "pdfcontentcommands_groups.h"
#include "pdfcontentcommands_images.h"
#include "pdfcontentcommands_shapes.h"
#include "pdfcontentcommands_text.h"
#include "pdfcontenteditsession.h"
#include "pdfcontentfragment.h"
#include "pdfcontentimages.h"
#include "pdfcontentgroups.h"
#include "pdfcontentstructure.h"
#include "pdfcontentstreamwriter.h"
#include "pdfcontentundostack.h"
#include "pdfdocument.h"
#include "pdfdocumentbuilder.h"
#include "pdfshadingwriter.h"

#include "pdfcatalog.h"
#include "pdfcms.h"
#include "pdfcontentdocumentwriter.h"
#include "pdffont.h"
#include "pdfoptionalcontent.h"
#include "pdfpage.h"
#include "pdfrenderer.h"
#include "pdftransparencyrenderer.h"

#include <QImage>
#include <QJsonArray>
#include <QJsonObject>
#include <QPainter>

#include <cmath>
#include <functional>
#include <limits>

using namespace pdf;

using Documents = pdftest::ContentTestDocuments;
using Factory = PDFContentCommandFactory;
using Key = PDFContentContainerKey;
using Kind = PDFContentNodeKind;
using Property = PDFContentStateProperty;
using Category = PDFContentResourceCategory;

/// A session over a document of the test
class ContentGroupsFixture : public pdftest::ContentSessionFixture
{
public:
    using ContentSessionFixture::ContentSessionFixture;

    /// The key of a page, whose container is loaded (not valid, when it cannot be loaded)
    Key page(PDFInteger pageIndex = 0) { return loadPage(pageIndex); }

    /// The node of a kind by its order in the tree (not valid, when there is none)
    PDFContentNodeReference node(const Key& key, Kind kind, size_t index = 0) const
    {
        const std::vector<PDFContentNodeId> ids = getNodeIds(key, kind);
        return index < ids.size() ? PDFContentNodeReference{ key, ids[index] } : PDFContentNodeReference();
    }

    PDFContentNodePointer get(const PDFContentNodeReference& reference) const
    {
        const PDFContentContainerPointer container = m_session->getContainer(reference.container);
        return container ? container->getNode(reference.node) : nullptr;
    }

    /// The written content of the current version of a container as its tokens (white space collapsed); the errors
    /// of the writer instead, when it fails
    QByteArray written(const Key& key) const
    {
        const PDFContentContainerPointer container = m_session->getContainer(key);
        if (!container)
        {
            return QByteArray("<not loaded>");
        }

        const PDFContentStreamWriteResult result = PDFContentStreamWriter::write(*container);
        if (!result.isSuccess())
        {
            QByteArray text("<error>");
            for (const PDFContentWriteError& error : result.errors)
            {
                text += ' ' + error.text.toUtf8();
            }
            return text;
        }

        return Documents::tokens(result.content);
    }

    /// The resources the writer gives with the content of a container
    PDFContentResources resources(const Key& key) const
    {
        const PDFContentContainerPointer container = m_session->getContainer(key);
        return container ? PDFContentStreamWriter::write(*container).resources : PDFContentResources();
    }

    /// The object of a name of the resources of a loaded container, as it was read
    PDFObject resource(const Key& key, Category category, const char* name) const
    {
        const PDFContentContainerPointer container = m_session->getContainer(key);
        return container ? container->getResources().getObject(category, name) : PDFObject();
    }

    /// The pattern of a name of the /Pattern resources of a loaded container (not valid, when it is no reference)
    PDFObjectReference pattern(const Key& key, const char* name) const
    {
        const PDFObject object = resource(key, Category::Pattern, name);
        return object.isReference() ? object.getReference() : PDFObjectReference();
    }

    /// The fill or the stroke color of the override of a node; no value, when its override does not set it
    std::optional<PDFContentColorValue> overrideColor(const PDFContentNodeReference& reference, bool isStroking = false) const
    {
        const PDFContentNodePointer item = get(reference);
        const PDFContentStateOverride* override = item ? item->getOverride() : nullptr;
        if (!override)
        {
            return std::nullopt;
        }

        auto it = override->properties.find(isStroking ? Property::StrokeColor : Property::FillColor);
        return it != override->properties.cend() ? std::optional<PDFContentColorValue>(it->second.color) : std::nullopt;
    }
};

class ContentGroupsTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    // Contract 11: the patterns of the document and SetPatternFill with an existing pattern
    void patternDescribed();
    void patternColored();
    void patternShading();
    void patternStroke();
    void patternUncolored();
    void patternUncoloredDefault();
    void patternSpaceReused();
    void patternOtherContainer();
    void patternSwitchesFillOn();
    void patternOfGroupLeaves();
    void patternListed();
    void patternListBound();
    void patternRefusals();
    void patternOwnCellThroughForm();
    void patternUnchanged();
    void patternMovedAfter();
    void patternUndoRedoJson();
    void patternJsonRefusals();

    // Contract 8: the number of the uses of a shared content, a unique copy of a form
    void usesLoaded();
    void usesNotLoaded();
    void usesSharedOwner();
    void usesAppearance();
    void usesOwnersCycle();
    void usesNewObject();
    void uniqueCopiesKeys();
    void uniqueStripsTags();
    void uniqueUse();
    void uniqueNested();
    void uniqueRefusals();
    void uniqueReadOnlyAfter();
    void uniqueWritten();
    void patternCellShared();
    void uniqueUndoRedoJson();

    // Contract 9: the attributes of a transparency group
    void groupIsGroup();
    void groupSetIsolated();
    void groupSetSpace();
    void groupSpaceRefusals();
    void groupIndirectDictionary();
    void groupKeepsKeys();
    void groupUnchanged();
    void groupSpaceIccProfile();
    void groupLuminosityMask();
    void makeGroupWritten();
    void makeGroupDefaultPlace();
    void makeGroupUnderMatrix();
    void makeGroupStrokeMargin();
    void makeGroupBox();
    void makeGroupStateAtPlace();
    void makeGroupSameLook();
    void makeGroupNotAdjacent();
    void makeGroupTagged();
    void makeGroupLayer();
    void makeGroupClipRefusals();
    void makeGroupRefusals();
    void makeGroupByReference();
    void makeGroupReadOnlyAfter();
    void makeGroupUndoRedoJson();
    void makeGroupInFormInherited();
    void makeGroupInFormWithoutResources();
    void makeGroupInFormSharedContexts();
    void rendererGroupIsolation();
    void makeGroupInFormExplicit();
    void makeGroupInFormTransparency();
    void makeGroupKnockoutParent();
    void makeGroupManyResourceObjects();
    void makeGroupComposited();
    void formContentByReference();

    // The cell of an uncolored tiling pattern (the one check of the engine)
    void uncoloredCellNewPath();
    void uncoloredCellSetColor();
    void uncoloredCellImage();
    void uncoloredCellImageMask();
    void uncoloredCellText();
    void uncoloredCellTextPart();
    void uncoloredCellShading();
    void uncoloredCellPaste();
    void uncoloredCellCopy();
    void uncoloredCellAccepted();

    // Contract 10: the model of an axial and of a radial shading, its reading and its writing
    void readExponential();
    void readExponentialDefaults();
    void readStitching();
    void readStitchingHardEdge();
    void readStitchingReversed();
    void readDomain();
    void readComponentArray();
    void readSampled();
    void readOtherTypes();
    void readBoundAtDomainEnd();
    void readOutOfRange();
    void readFunctionWalk();
    void writeTwoStops();
    void writeThreeStops();
    void writeHardEdge();
    void writeKeepsKeys();
    void writeSpaceByReference();
    void writeBackgroundConverted();
    void roundTrip();
    void roundTripRendered();
    void checkRefusals();
    void handlesPattern();
    void handlesOperator();
    void newAxial();
    void newRadial();
    void newWhitePerSpace();
    void newDegenerateBox();
    void patternNewAxial();

    // Contract 10 (command): EditShading
    void editPatternNewObject();
    void editOperatorNewObject();
    void editStops();
    void editSampledFirstChange();
    void editSpace();
    void editMerged();
    void editMergeKey();
    void editRefusals();
    void editUnchanged();
    void editUndoRedoJson();

private:
    using Reals = std::vector<PDFReal>;
    using ObjectFactory = std::function<PDFObject(PDFDocumentBuilder*)>;

    /// The numbers of an array object (a not-a-number for an item, which is no number; nothing for another object)
    static Reals numbers(const PDFObject& object)
    {
        Reals result;
        if (object.isArray())
        {
            for (size_t i = 0; i < object.getArray()->getCount(); ++i)
            {
                const PDFObject& item = object.getArray()->getItem(i);
                result.push_back(item.isInt() ? PDFReal(item.getInteger()) : (item.isReal() ? item.getReal() : std::numeric_limits<PDFReal>::quiet_NaN()));
            }
        }
        return result;
    }

    /// The keys of a dictionary object, sorted
    static QByteArrayList keys(const PDFObject& object)
    {
        QByteArrayList result;
        if (object.isDictionary())
        {
            for (size_t i = 0; i < object.getDictionary()->getCount(); ++i)
            {
                result << object.getDictionary()->getKey(i).getString();
            }
        }
        std::sort(result.begin(), result.end());
        return result;
    }

    /// The value of a key of a dictionary object (a null object: none)
    static PDFObject value(const PDFObject& object, const char* key)
    {
        return object.isDictionary() ? object.getDictionary()->get(key) : PDFObject();
    }

    /// << /FunctionType 2 /Domain [...] /C0 [...] /C1 [...] /N n >> (ISO 32000-2, 7.10.3); an empty color: no key
    static PDFObject exponential(const Reals& c0, const Reals& c1, PDFReal n, const Reals& domain = { 0, 1 }, Documents::DictionaryEntries more = { })
    {
        more.emplace_back("FunctionType", PDFObject::createInteger(2));
        more.emplace_back("Domain", Documents::createNumberArrayObject(domain));
        more.emplace_back("N", PDFObject::createReal(n));
        if (!c0.empty())
        {
            more.emplace_back("C0", Documents::createNumberArrayObject(c0));
        }
        if (!c1.empty())
        {
            more.emplace_back("C1", Documents::createNumberArrayObject(c1));
        }
        return Documents::createDictionaryObject(std::move(more));
    }

    /// << /FunctionType 3 /Domain [...] /Functions [...] /Bounds [...] /Encode [...] >> (ISO 32000-2, 7.10.4)
    static PDFObject stitching(std::vector<PDFObject> functions, const Reals& bounds, const Reals& encode, const Reals& domain = { 0, 1 })
    {
        return Documents::createDictionaryObject({ { "FunctionType", PDFObject::createInteger(3) },
                                                   { "Domain", Documents::createNumberArrayObject(domain) },
                                                   { "Functions", Documents::createArrayObject(std::move(functions)) },
                                                   { "Bounds", Documents::createNumberArrayObject(bounds) },
                                                   { "Encode", Documents::createNumberArrayObject(encode) } });
    }

    /// A shading dictionary << /ShadingType type /ColorSpace space /Coords [...] /Function function ... >>
    static PDFObject shadingObject(int type, const PDFObject& colorSpace, const Reals& coords, const PDFObject& function, Documents::DictionaryEntries more = { })
    {
        more.emplace_back("ShadingType", PDFObject::createInteger(type));
        more.emplace_back("ColorSpace", colorSpace);
        more.emplace_back("Coords", Documents::createNumberArrayObject(coords));
        more.emplace_back("Function", function);
        return Documents::createDictionaryObject(std::move(more));
    }

    /// An axial shading with /Coords [0 0 100 0] in a device space
    static PDFObject axial(const PDFObject& function, const char* space = "DeviceRGB", Documents::DictionaryEntries more = { })
    {
        return shadingObject(2, PDFObject::createName(space), { 0, 0, 100, 0 }, function, std::move(more));
    }

    /// A document of one page with the content, /Shading << /Sh0 (the shading) >> and /Pattern << /P0 (an indirect
    /// shading pattern of the same shading with the matrix; no /Matrix for an empty one) >>
    static PDFDocument shadingDocument(const QByteArray& content, const ObjectFactory& createShading, const Reals& patternMatrix = { })
    {
        return Documents::createDocument(content, [&createShading, &patternMatrix](PDFDocumentBuilder* builder)
        {
            const PDFObject shading = createShading(builder);
            Documents::DictionaryEntries pattern = { { "Type", PDFObject::createName("Pattern") }, { "PatternType", PDFObject::createInteger(2) }, { "Shading", shading } };
            if (!patternMatrix.empty())
            {
                pattern.emplace_back("Matrix", Documents::createNumberArrayObject(patternMatrix));
            }

            PDFDictionaryBuilder resources;
            resources.addEntry(PDFInplaceOrMemoryString("Shading"), Documents::createDictionaryObject({ { "Sh0", shading } }));
            resources.addEntry(PDFInplaceOrMemoryString("Pattern"), Documents::createDictionaryObject({ { "P0", Documents::addObject(builder, Documents::createDictionaryObject(std::move(pattern))) } }));
            return resources;
        });
    }

    static PDFDocument shadingDocument(const QByteArray& content, const PDFObject& shading, const Reals& patternMatrix = { })
    {
        return shadingDocument(content, [&shading](PDFDocumentBuilder*) { return shading; }, patternMatrix);
    }

    /// The model of the shading /Sh0 of a document, which does not paint it
    static std::optional<PDFContentShadingModel> readShading(const ObjectFactory& createShading, QString* errorText = nullptr)
    {
        ContentGroupsFixture fixture(shadingDocument("0 0 1 1 re f", createShading));
        const Key key = fixture.page();
        QString text;
        std::optional<PDFContentShadingModel> model = PDFShadingWriter::read(fixture.session(), fixture.resource(key, Category::Shading, "Sh0"), &text);
        if (errorText)
        {
            *errorText = text;
        }
        return model;
    }

    static std::optional<PDFContentShadingModel> readShading(const PDFObject& shading, QString* errorText = nullptr)
    {
        return readShading([&shading](PDFDocumentBuilder*) { return shading; }, errorText);
    }

    /// The stops of a model as a text: "offset:[c1 c2 ...]^exponent | ..." (10 significant digits)
    static QByteArray stopsText(const std::vector<PDFContentShadingStop>& stops)
    {
        QByteArrayList items;
        for (const PDFContentShadingStop& stop : stops)
        {
            QByteArrayList color;
            for (const PDFReal component : stop.color)
            {
                color << QByteArray::number(component, 'g', 10);
            }
            items << QByteArray::number(stop.offset, 'g', 10) + ":[" + color.join(' ') + "]^" + QByteArray::number(stop.exponent, 'g', 10);
        }
        return items.join(" | ");
    }

    /// A model of an axial shading [0 0 100 0], extended at both ends, in DeviceRGB
    static PDFContentShadingModel axialModel(std::vector<PDFContentShadingStop> stops)
    {
        PDFContentShadingModel model;
        model.shadingType = 2;
        model.isEditable = true;
        model.isExact = true;
        model.start = QPointF(0, 0);
        model.end = QPointF(100, 0);
        model.isExtendedBefore = true;
        model.isExtendedAfter = true;
        model.space = PDFContentColorSpace::createDevice(PDFContentColorFamily::DeviceRGB);
        model.stops = std::move(stops);
        return model;
    }

    /// Two models are the same shading: the type, the coordinates, the extensions, the space and the stops (within
    /// 1e-9)
    static bool isSameModel(const PDFContentShadingModel& left, const PDFContentShadingModel& right)
    {
        bool result = left.shadingType == right.shadingType && left.start == right.start && left.end == right.end && left.startRadius == right.startRadius &&
                      left.endRadius == right.endRadius && left.isExtendedBefore == right.isExtendedBefore && left.isExtendedAfter == right.isExtendedAfter &&
                      left.space.isEqual(right.space) && left.stops.size() == right.stops.size();
        for (size_t i = 0; result && i < left.stops.size(); ++i)
        {
            result = std::abs(left.stops[i].offset - right.stops[i].offset) <= 1e-9 && std::abs(left.stops[i].exponent - right.stops[i].exponent) <= 1e-9 &&
                     left.stops[i].color.size() == right.stops[i].color.size();
            for (size_t j = 0; result && j < left.stops[i].color.size(); ++j)
            {
                result = std::abs(left.stops[i].color[j] - right.stops[i].color[j]) <= 1e-9;
            }
        }
        return result;
    }

    /// The pattern object of the fill (or stroke) override of a node as the session sees it (a null object: none)
    static PDFObject overridePattern(const ContentGroupsFixture& fixture, const PDFContentNodeReference& reference, bool isStroking = false)
    {
        const std::optional<PDFContentColorValue> color = fixture.overrideColor(reference, isStroking);
        return (color && color->patternObject.isReference()) ? fixture.session()->getObject(color->patternObject) : PDFObject();
    }

    /// The first page of a document rendered into an image of 200 x 200 points (PDFRenderer with the default
    /// features, the generic color management, a white background)
    static QImage renderPage(const PDFDocument& document)
    {
        PDFCMSGeneric cms;
        PDFFontCache fontCache(32, 32);
        PDFICCProfileCache iccProfileCache;
        PDFOptionalContentActivity activity(&document, OCUsage::View, nullptr);
        fontCache.setDocument(PDFModifiedDocument(const_cast<PDFDocument*>(&document), &activity));
        iccProfileCache.setDocument(PDFModifiedDocument(const_cast<PDFDocument*>(&document), &activity));

        PDFRenderer renderer(&document, &fontCache, &iccProfileCache, &cms, &activity, PDFRenderer::Features(), PDFMeshQualitySettings());

        QImage image(QSize(Documents::PAGE_SIZE, Documents::PAGE_SIZE), QImage::Format_RGB888);
        image.fill(Qt::white);

        QPainter painter(&image);
        renderer.render(&painter, QRectF(QPointF(0, 0), QSizeF(image.size())), 0);
        painter.end();
        return image;
    }

    /// The first page of a document composited by the transparency renderer of the core (PDFTransparencyRenderer: it
    /// composites knockout and isolated groups, which the painter of renderPage does not) into an image of 200 x 200
    /// points on white paper
    static QImage renderPageComposited(const PDFDocument& document)
    {
        const PDFPage* page = document.getCatalog()->getPage(0);

        PDFCMSGeneric cms;
        PDFFontCache fontCache(32, 32);
        PDFICCProfileCache iccProfileCache;
        PDFOptionalContentActivity activity(&document, OCUsage::View, nullptr);
        fontCache.setDocument(PDFModifiedDocument(const_cast<PDFDocument*>(&document), &activity));
        iccProfileCache.setDocument(PDFModifiedDocument(const_cast<PDFDocument*>(&document), &activity));

        const QSize imageSize(Documents::PAGE_SIZE, Documents::PAGE_SIZE);
        PDFInkMapper inkMapper(nullptr, &document);
        PDFTransparencyRendererSettings settings;
        const QTransform pagePointToDevicePoint = PDFRenderer::createPagePointToDevicePointMatrix(page, QRect(QPoint(0, 0), imageSize));
        PDFTransparencyRenderer renderer(page, &document, &fontCache, &iccProfileCache, &cms, &activity, &inkMapper, settings, pagePointToDevicePoint);
        renderer.beginPaint(imageSize);
        renderer.processContents();
        renderer.endPaint();
        return renderer.toImage(false, true, PDFRGB{ 1.0f, 1.0f, 1.0f }).convertToFormat(QImage::Format_RGB888);
    }

    /// The number of the pixels, in which two images of one size differ by more than \p tolerance in a channel (all
    /// pixels for two sizes)
    static int differentPixels(const QImage& left, const QImage& right, int tolerance)
    {
        if (left.size() != right.size())
        {
            return left.width() * left.height();
        }

        int count = 0;
        for (int y = 0; y < left.height(); ++y)
        {
            for (int x = 0; x < left.width(); ++x)
            {
                const QRgb a = left.pixel(x, y);
                const QRgb b = right.pixel(x, y);
                count += (qAbs(qRed(a) - qRed(b)) > tolerance || qAbs(qGreen(a) - qGreen(b)) > tolerance || qAbs(qBlue(a) - qBlue(b)) > tolerance) ? 1 : 0;
            }
        }
        return count;
    }

    /// A document, whose page draws the form /Fm0 by \p pageContent; the form has the content and the entries
    static PDFDocument formUsesDocument(const QByteArray& pageContent, const QByteArray& formContent, Documents::DictionaryEntries entries = { })
    {
        return formsDocument({ pageContent }, [&formContent, &entries](PDFDocumentBuilder* builder)
        {
            return Documents::DictionaryEntries{ { "Fm0", addForm(builder, formContent, entries) } };
        });
    }

    /// The number of the pixels of an image, which are not white
    static int paintedPixels(const QImage& image)
    {
        int count = 0;
        for (int y = 0; y < image.height(); ++y)
        {
            for (int x = 0; x < image.width(); ++x)
            {
                count += image.pixel(x, y) != qRgb(255, 255, 255) ? 1 : 0;
            }
        }
        return count;
    }

    /// A form XObject /BBox [0 0 10 10] with the content and more entries of its dictionary (/Resources << >>, when
    /// the entries give none)
    static PDFObject addForm(PDFDocumentBuilder* builder, const QByteArray& content, Documents::DictionaryEntries entries = { })
    {
        bool hasResources = false;
        for (const auto& entry : entries)
        {
            hasResources = hasResources || entry.first == "Resources";
        }
        if (!hasResources)
        {
            entries.emplace_back("Resources", Documents::createDictionaryObject({ }));
        }
        entries.emplace_back("Type", PDFObject::createName("XObject"));
        entries.emplace_back("Subtype", PDFObject::createName("Form"));
        entries.emplace_back("BBox", Documents::createIntegerArrayObject({ 0, 0, 10, 10 }));
        return Documents::addStreamObject(builder, std::move(entries), content);
    }

    /// A document with one page per content; every page has the XObject resources the factory gives (called once)
    static PDFDocument formsDocument(const QList<QByteArray>& contents, const std::function<Documents::DictionaryEntries(PDFDocumentBuilder*)>& createForms,
                                     const std::function<void(PDFDocumentBuilder*, PDFObjectReference)>& finishFirstPage = { })
    {
        PDFDocumentBuilder builder;
        const Documents::DictionaryEntries forms = createForms(&builder);
        bool isFirst = true;
        for (const QByteArray& content : contents)
        {
            const PDFObjectReference page = builder.appendPage(QRectF(0, 0, Documents::PAGE_SIZE, Documents::PAGE_SIZE));
            builder.mergeTo(page, Documents::createDictionaryObject({ { "Contents", Documents::addStreamObject(&builder, Documents::DictionaryEntries(), content) },
                                                                      { "Resources", Documents::createDictionaryObject({ { "XObject", Documents::createDictionaryObject(forms) } }) } }));
            if (isFirst && finishFirstPage)
            {
                finishFirstPage(&builder, page);
            }
            isFirst = false;
        }
        return builder.build();
    }

    /// The form of a name of the XObject resources of a loaded container (not valid, when it is no reference)
    static PDFObjectReference formOf(const ContentGroupsFixture& fixture, const Key& key, const char* name)
    {
        const PDFObject object = fixture.resource(key, Category::XObject, name);
        return object.isReference() ? object.getReference() : PDFObjectReference();
    }

    /// The dictionary of the stream of a form as the session sees it (nullptr: no stream)
    static const PDFDictionary* formDictionary(const PDFObject& form)
    {
        return form.isStream() ? form.getStream()->getDictionary() : nullptr;
    }

    /// A document with the form /Fm0, whose dictionary has the entries, drawn once by the page
    static PDFDocument groupDocument(Documents::DictionaryEntries entries)
    {
        return formsDocument({ "/Fm0 Do" }, [&entries](PDFDocumentBuilder* builder)
        {
            return Documents::DictionaryEntries{ { "Fm0", addForm(builder, "0 0 5 5 re f", entries) } };
        });
    }

    /// The group dictionary of the form of a use as the session sees it now (a null object: none)
    static PDFObject groupOf(const ContentGroupsFixture& fixture, const PDFContentNodeReference& use)
    {
        const PDFContentNodePointer node = fixture.get(use);
        const PDFObject form = node ? fixture.session()->getObjectByReference(node->getData().xobject) : PDFObject();
        const PDFDictionary* dictionary = formDictionary(form);
        return dictionary ? fixture.session()->getObject(dictionary->get("Group")) : PDFObject();
    }

    /// The kinds of the patterns of the test documents
    enum class Pattern
    {
        Colored,    ///< /PatternType 1 /PaintType 1 /TilingType 1 /BBox [0 0 10 10] /XStep 10 /YStep 10 /Resources << >>, the cell "1 0 0 rg 0 0 5 5 re f"
        Uncolored,  ///< The same with /PaintType 2 and the cell "0 0 6 6 re f" (no color operator: ISO 32000-2, 8.7.3.3)
        Axial       ///< << /Type /Pattern /PatternType 2 /Shading << /ShadingType 2 /ColorSpace /DeviceRGB /Coords [0 0 100 0] /Function << /FunctionType 2 /Domain [0 1] /C0 [1 0 0] /C1 [0 0 1] /N 1 >> >> >>
    };

    /// Adds a pattern of a kind to the document, returns the reference to it as an object
    static PDFObject addPattern(PDFDocumentBuilder* builder, Pattern pattern)
    {
        if (pattern == Pattern::Axial)
        {
            const PDFObject function = Documents::createDictionaryObject({ { "FunctionType", PDFObject::createInteger(2) },
                                                                           { "Domain", Documents::createIntegerArrayObject({ 0, 1 }) },
                                                                           { "C0", Documents::createIntegerArrayObject({ 1, 0, 0 }) },
                                                                           { "C1", Documents::createIntegerArrayObject({ 0, 0, 1 }) },
                                                                           { "N", PDFObject::createInteger(1) } });
            const PDFObject shading = Documents::createDictionaryObject({ { "ShadingType", PDFObject::createInteger(2) },
                                                                          { "ColorSpace", PDFObject::createName("DeviceRGB") },
                                                                          { "Coords", Documents::createIntegerArrayObject({ 0, 0, 100, 0 }) },
                                                                          { "Function", function } });
            return Documents::addObject(builder, Documents::createDictionaryObject({ { "Type", PDFObject::createName("Pattern") },
                                                                                     { "PatternType", PDFObject::createInteger(2) },
                                                                                     { "Shading", shading } }));
        }

        const bool isColored = pattern == Pattern::Colored;
        return Documents::addStreamObject(builder, { { "Type", PDFObject::createName("Pattern") },
                                                     { "PatternType", PDFObject::createInteger(1) },
                                                     { "PaintType", PDFObject::createInteger(isColored ? 1 : 2) },
                                                     { "TilingType", PDFObject::createInteger(1) },
                                                     { "BBox", Documents::createIntegerArrayObject({ 0, 0, 10, 10 }) },
                                                     { "XStep", PDFObject::createInteger(10) },
                                                     { "YStep", PDFObject::createInteger(10) },
                                                     { "Resources", Documents::createDictionaryObject({ }) } },
                                          isColored ? QByteArray("1 0 0 rg 0 0 5 5 re f") : QByteArray("0 0 6 6 re f"));
    }

    /// The image /Im1 (1 x 1, DeviceGray) of the documents
    static PDFObject addImage(PDFDocumentBuilder* builder)
    {
        return Documents::addStreamObject(builder, { { "Type", PDFObject::createName("XObject") },
                                                     { "Subtype", PDFObject::createName("Image") },
                                                     { "Width", PDFObject::createInteger(1) },
                                                     { "Height", PDFObject::createInteger(1) },
                                                     { "ColorSpace", PDFObject::createName("DeviceGray") },
                                                     { "BitsPerComponent", PDFObject::createInteger(8) } }, QByteArray(1, '\x40'));
    }

    /// A page with the content, the patterns /P0, /P1, ... of the kinds in their order and the image /Im1
    static PDFDocument patternDocument(const QByteArray& content, const std::vector<Pattern>& patterns)
    {
        return Documents::createDocument(content, [&patterns](PDFDocumentBuilder* builder)
        {
            Documents::DictionaryEntries entries;
            for (size_t i = 0; i < patterns.size(); ++i)
            {
                entries.emplace_back(QByteArray("P") + QByteArray::number(qulonglong(i)), addPattern(builder, patterns[i]));
            }

            PDFDictionaryBuilder resources;
            resources.addEntry(PDFInplaceOrMemoryString("Pattern"), Documents::createDictionaryObject(std::move(entries)));
            resources.addEntry(PDFInplaceOrMemoryString("XObject"), Documents::createDictionaryObject({ { "Im1", addImage(builder) } }));
            return resources;
        });
    }

    /// A document of three pages [0 0 200 200]:
    ///   page 1  "0 0 10 10 re f", /Pattern << /PS (the shared colored pattern) /PA (a colored pattern of its own) >>
    ///   page 2  "0 0 10 10 re f", /Pattern << /PB (an axial shading pattern of its own) /PS (the shared one) >>
    ///   page 3  "0 0 10 10 re f", /Pattern << /PC (an uncolored pattern of its own) >>
    ///   page 4  "0 0 10 10 re f", no /Pattern resources
    static PDFDocument pagesDocument()
    {
        PDFDocumentBuilder builder;
        const PDFObject shared = addPattern(&builder, Pattern::Colored);
        const PDFObject ownA = addPattern(&builder, Pattern::Colored);
        const PDFObject ownB = addPattern(&builder, Pattern::Axial);
        const PDFObject ownC = addPattern(&builder, Pattern::Uncolored);

        const std::vector<Documents::DictionaryEntries> patterns = { { { "PS", shared }, { "PA", ownA } }, { { "PB", ownB }, { "PS", shared } }, { { "PC", ownC } }, { } };
        for (const Documents::DictionaryEntries& entries : patterns)
        {
            Documents::DictionaryEntries resources;
            if (!entries.empty())
            {
                resources.emplace_back("Pattern", Documents::createDictionaryObject(entries));
            }
            builder.mergeTo(builder.appendPage(QRectF(0, 0, Documents::PAGE_SIZE, Documents::PAGE_SIZE)),
                            Documents::createDictionaryObject({ { "Contents", Documents::addStreamObject(&builder, Documents::DictionaryEntries(), "0 0 10 10 re f") },
                                                                { "Resources", Documents::createDictionaryObject(std::move(resources)) } }));
        }
        return builder.build();
    }

    static QTransform matrix(qreal a, qreal b, qreal c, qreal d, qreal e, qreal f) { return QTransform(a, b, c, d, e, f); }

    /// The text of the one check of the engine for the cell of an uncolored pattern (the decision "Request 1 of K4")
    static QString uncoloredText()
    {
        return QStringLiteral("The cell of an uncolored pattern takes its color from the object that uses it; a color cannot be set inside of it.");
    }

    /// The two cells of Documents::createTwoTilingPatternsDocument, loaded (a cell is loaded only, when its page
    /// paints with the pattern): /PU has the cell "0 0 6 6 re f" (/PaintType 2), /PC the cell "1 0 0 rg 0 0 5 5 re f
    /// 0 0 1 rg 5 5 5 5 re f" (/PaintType 1)
    static std::pair<Key, Key> loadCells(ContentGroupsFixture& fixture)
    {
        const Key key = fixture.page();
        const Key uncolored = Key::createPatternCell(fixture.pattern(key, "PU"));
        const Key colored = Key::createPatternCell(fixture.pattern(key, "PC"));
        return fixture.loadContainer(uncolored) && fixture.loadContainer(colored) ? std::make_pair(uncolored, colored) : std::make_pair(Key(), Key());
    }

    static PDFDocument cellsDocument() { return Documents::createTwoTilingPatternsDocument(); }

    /// A command, which the check refuses in the uncolored cell - the model, the undo stack and the new objects of
    /// the session unchanged - and which the colored cell takes (the check is of /PaintType 2 only)
    static void verifyRefusedInUncoloredCell(const std::function<PDFContentCommandPointer(ContentGroupsFixture&, const Key&)>& create, const QString& text = uncoloredText())
    {
        ContentGroupsFixture fixture(cellsDocument());
        const std::pair<Key, Key> cells = loadCells(fixture);
        QVERIFY(cells.first.isValid() && cells.second.isValid());
        const QByteArray before = fixture.written(cells.first);
        const PDFContentContainerPointer containerBefore = fixture.session()->getContainer(cells.first);
        const PDFInteger objectNumberBefore = fixture.session()->getNextNewObjectNumber();

        QString errorText;
        QVERIFY(!fixture.execute(create(fixture, cells.first), &errorText));
        QCOMPARE(errorText, text);
        QCOMPARE(fixture.written(cells.first), before);
        QVERIFY(fixture.session()->getContainer(cells.first) == containerBefore);
        QCOMPARE(fixture.session()->getUndoStack()->getCount(), size_t(0));
        QVERIFY(fixture.session()->getNewObject(PDFObjectReference(objectNumberBefore, PDFContentEditSession::NEW_OBJECT_GENERATION)).isNull());

        const QByteArray coloredBefore = fixture.written(cells.second);
        QVERIFY2(fixture.execute(create(fixture, cells.second), &errorText), qPrintable(errorText));
        QVERIFY(fixture.written(cells.second) != coloredBefore);
        QCOMPARE(fixture.session()->getUndoStack()->getCount(), size_t(1));
    }

    /// A page with the content and no resources
    static PDFDocument plainDocument(const QByteArray& content)
    {
        return Documents::createDocument(content, [](PDFDocumentBuilder*) { return PDFDictionaryBuilder(); });
    }

    /// The stream of the form of a use as the session sees it (a null object: none)
    static PDFObject formOfUse(const ContentGroupsFixture& fixture, const PDFContentNodeReference& use)
    {
        const PDFContentNodePointer node = fixture.get(use);
        return node ? fixture.session()->getObjectByReference(node->getData().xobject) : PDFObject();
    }

    /// The content of a form as its tokens
    static QByteArray contentOf(const PDFObject& form)
    {
        return form.isStream() ? Documents::tokens(*form.getStream()->getContent()) : QByteArray("<no stream>");
    }

    /// The tokens name an operator, which sets a color (ISO 32000-2, 8.6.8)
    static bool hasColorOperator(const QByteArray& tokens)
    {
        for (const QByteArray& token : tokens.split(' '))
        {
            for (const char* name : { "g", "G", "rg", "RG", "k", "K", "cs", "CS", "sc", "SC", "scn", "SCN" })
            {
                if (token == name)
                {
                    return true;
                }
            }
        }
        return false;
    }

    /// The nodes of a kind of a container, the first \p count of them
    static std::vector<PDFContentNodeReference> nodesOf(const ContentGroupsFixture& fixture, const Key& key, Kind kind, size_t count)
    {
        std::vector<PDFContentNodeReference> nodes;
        for (size_t i = 0; i < count; ++i)
        {
            nodes.push_back(fixture.node(key, kind, i));
        }
        return nodes;
    }

    /// The box of a new group of the first \p count paths of a page with the content
    static QRectF groupBoxOf(const QByteArray& content, size_t count = 1)
    {
        ContentGroupsFixture fixture(plainDocument(content));
        const Key key = fixture.page();
        std::vector<PDFContentNodeId> ids;
        for (const PDFContentNodeReference& node : nodesOf(fixture, key, Kind::Path, count))
        {
            ids.push_back(node.node);
        }
        return PDFContentTransparencyGroups::getGroupBox(fixture.session(), key, ids);
    }

    /// The number of the entries of a category
    static size_t count(const PDFContentResources& resources, Category category) { return resources.getEntries(category).size(); }
};

void ContentGroupsTest::patternDescribed()
{
    // ISO 32000-2, 8.7.3.1 (a tiling pattern: /PatternType 1, /PaintType 1 colored, 2 uncolored), 8.7.4.3 (a shading
    // pattern: /PatternType 2 with /Shading)
    ContentGroupsFixture fixture(patternDocument("/Pattern cs /P0 scn 0 0 10 10 re f 0 0 10 10 re S /Pattern CS /P2 SCN 0 0 10 10 re B BT ET",
                                                 { Pattern::Colored, Pattern::Uncolored, Pattern::Axial }));
    const Key key = fixture.page();
    QVERIFY(key.isValid());

    const std::optional<PDFContentPatternInfo> colored = PDFContentPatterns::describe(fixture.session(), fixture.resource(key, Category::Pattern, "P0"));
    const std::optional<PDFContentPatternInfo> uncolored = PDFContentPatterns::describe(fixture.session(), fixture.resource(key, Category::Pattern, "P1"));
    const std::optional<PDFContentPatternInfo> axial = PDFContentPatterns::describe(fixture.session(), fixture.resource(key, Category::Pattern, "P2"));
    QVERIFY(colored && uncolored && axial);
    QCOMPARE(colored->kind, PDFContentPatternInfo::Kind::ColoredTiling);
    QCOMPARE(uncolored->kind, PDFContentPatternInfo::Kind::UncoloredTiling);
    QCOMPARE(axial->kind, PDFContentPatternInfo::Kind::Shading);
    QCOMPARE(axial->shadingType, 2);
    QCOMPARE(colored->object, fixture.resource(key, Category::Pattern, "P0"));

    // No pattern: an image, a reference, which names nothing, a number
    QVERIFY(!PDFContentPatterns::describe(fixture.session(), fixture.resource(key, Category::XObject, "Im1")));
    QVERIFY(!PDFContentPatterns::describe(fixture.session(), PDFObject::createReference(PDFObjectReference(99999, 0))));
    QVERIFY(!PDFContentPatterns::describe(fixture.session(), PDFObject::createInteger(1)));

    // The pattern of a node: the first path is filled with /P0 and not stroked with a pattern; the second path has
    // the fill pattern of the state too (it is still set) and no stroke pattern; the third one has both
    const PDFContentNodeReference first = fixture.node(key, Kind::Path, 0);
    const PDFContentNodeReference third = fixture.node(key, Kind::Path, 2);
    QCOMPARE(PDFContentPatterns::getPatternOfNode(fixture.session(), key, first.node, false), fixture.resource(key, Category::Pattern, "P0"));
    QVERIFY(PDFContentPatterns::getPatternOfNode(fixture.session(), key, first.node, true).isNull());
    QCOMPARE(PDFContentPatterns::getPatternOfNode(fixture.session(), key, third.node, false), fixture.resource(key, Category::Pattern, "P0"));
    QCOMPARE(PDFContentPatterns::getPatternOfNode(fixture.session(), key, third.node, true), fixture.resource(key, Category::Pattern, "P2"));

    // An override wins over the content; a node of another kind has no pattern
    QVERIFY(fixture.execute(PDFContentGroupCommands::createSetPatternFill({ first }, false, fixture.pattern(key, "P2"), std::nullopt)));
    QCOMPARE(PDFContentPatterns::getPatternOfNode(fixture.session(), key, first.node, false), fixture.resource(key, Category::Pattern, "P2"));
    QVERIFY(PDFContentPatterns::getPatternOfNode(fixture.session(), key, fixture.session()->getContainer(key)->getRoot()->getId(), false).isNull());
}

void ContentGroupsTest::patternColored()
{
    // ISO 32000-2, 8.7.3.2: a colored tiling pattern is selected by the Pattern space without an underlying space and
    // the name of the pattern as the only operand of scn
    ContentGroupsFixture fixture(patternDocument("0 0 10 10 re f", { Pattern::Colored }));
    const Key key = fixture.page();
    const PDFObjectReference pattern = fixture.pattern(key, "P0");
    QVERIFY(pattern.isValid());

    const PDFInteger objectNumberBefore = fixture.session()->getNextNewObjectNumber();
    QString errorText;
    QVERIFY2(fixture.execute(PDFContentGroupCommands::createSetPatternFill({ fixture.node(key, Kind::Path) }, false, pattern, std::nullopt), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), QByteArray("q /Pattern cs /P0 scn 0 0 10 10 re f Q"));

    // By reference under the name it has: one /Pattern entry, no color space entry, no new object of the session
    const PDFContentResources resources = fixture.resources(key);
    QCOMPARE(count(resources, Category::Pattern), size_t(1));
    QCOMPARE(resources.getObject(Category::Pattern, "P0"), PDFObject::createReference(pattern));
    QCOMPARE(count(resources, Category::ColorSpace), size_t(0));
    QCOMPARE(fixture.session()->getNextNewObjectNumber(), objectNumberBefore);

    // The value of the override: no color space object, no components, the pattern
    const std::optional<PDFContentColorValue> color = fixture.overrideColor(fixture.node(key, Kind::Path));
    QVERIFY(color.has_value());
    QVERIFY(color->deviceSpace.isEmpty() && color->colorSpaceObject.isNull() && color->components.empty());
    QCOMPARE(color->patternObject, PDFObject::createReference(pattern));
}

void ContentGroupsTest::patternShading()
{
    // ISO 32000-2, 8.7.4.2: a shading pattern is selected as a colored tiling pattern is
    ContentGroupsFixture fixture(patternDocument("0 0 10 10 re f", { Pattern::Axial }));
    const Key key = fixture.page();
    const PDFObjectReference pattern = fixture.pattern(key, "P0");

    QString errorText;
    QVERIFY2(fixture.execute(PDFContentGroupCommands::createSetPatternFill({ fixture.node(key, Kind::Path) }, false, pattern, std::nullopt), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), QByteArray("q /Pattern cs /P0 scn 0 0 10 10 re f Q"));
    QCOMPARE(count(fixture.resources(key), Category::Pattern), size_t(1));
}

void ContentGroupsTest::patternStroke()
{
    // ISO 32000-2, 8.6.8: CS and SCN are the stroking forms
    ContentGroupsFixture fixture(patternDocument("0 0 10 10 re S", { Pattern::Colored }));
    const Key key = fixture.page();

    QString errorText;
    QVERIFY2(fixture.execute(PDFContentGroupCommands::createSetPatternFill({ fixture.node(key, Kind::Path) }, true, fixture.pattern(key, "P0"), std::nullopt), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), QByteArray("q /Pattern CS /P0 SCN 0 0 10 10 re S Q"));

    // The fill is untouched: a stroke pattern switches nothing on
    QVERIFY(!fixture.overrideColor(fixture.node(key, Kind::Path), false).has_value());
    QVERIFY(!fixture.get(fixture.node(key, Kind::Path))->getData().paint.fill);
}

void ContentGroupsTest::patternUncolored()
{
    // ISO 32000-2, 8.7.3.3: an uncolored tiling pattern needs the space [/Pattern <base>] and the components of the
    // base color in front of the name of the pattern. The path is filled with "1 0 0 rg": the base is DeviceRGB 1 0 0.
    // The name of the new color space entry is /CS1 in every row of this program: PDFContentResources::allocateName
    // gives the prefix and the smallest POSITIVE number, which is free (the head of pdfcontentcommands_groups.h
    // writes /CS0 in its examples; the name comes from the allocator of stage E0, which the same head names).
    ContentGroupsFixture fixture(patternDocument("1 0 0 rg 0 0 10 10 re f", { Pattern::Colored, Pattern::Uncolored }));
    const Key key = fixture.page();
    const PDFObjectReference pattern = fixture.pattern(key, "P1");
    const PDFInteger objectNumberBefore = fixture.session()->getNextNewObjectNumber();

    QString errorText;
    QVERIFY2(fixture.execute(PDFContentGroupCommands::createSetPatternFill({ fixture.node(key, Kind::Path) }, false, pattern, std::nullopt), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), QByteArray("1 0 0 rg q /CS1 cs 1 0 0 /P1 scn 0 0 10 10 re f Q"));

    // The space is a direct two-item array of the resources: no object is created
    const PDFContentResources resources = fixture.resources(key);
    QCOMPARE(count(resources, Category::ColorSpace), size_t(1));
    QCOMPARE(resources.getObject(Category::ColorSpace, "CS1"), Documents::createArrayObject({ PDFObject::createName("Pattern"), PDFObject::createName("DeviceRGB") }));
    QCOMPARE(count(resources, Category::Pattern), size_t(2));
    QCOMPARE(fixture.session()->getNextNewObjectNumber(), objectNumberBefore);

    // A base color of the caller wins over the color of the paint (DeviceCMYK 0 0 0 1: "/CS1 cs 0 0 0 1 /P1 scn" with
    // [/Pattern /DeviceCMYK]). The check of the color is PDFContentColorSpaces::check of the colors package.
    ContentGroupsFixture given(patternDocument("1 0 0 rg 0 0 10 10 re f", { Pattern::Colored, Pattern::Uncolored }));
    const Key givenKey = given.page();
    PDFContentColor base = PDFContentColor::createInitial(PDFContentColorSpace::createDevice(PDFContentColorFamily::DeviceCMYK));
    PDFContentColor checked = base;
    QString checkText;
    QVERIFY2(PDFContentColorSpaces::check(&checked, &checkText), qPrintable(checkText));

    QVERIFY2(given.execute(PDFContentGroupCommands::createSetPatternFill({ given.node(givenKey, Kind::Path) }, false, given.pattern(givenKey, "P1"), base), &errorText), qPrintable(errorText));
    QCOMPARE(given.written(givenKey), QByteArray("1 0 0 rg q /CS1 cs 0 0 0 1 /P1 scn 0 0 10 10 re f Q"));
    QCOMPARE(given.resources(givenKey).getObject(Category::ColorSpace, "CS1"), Documents::createArrayObject({ PDFObject::createName("Pattern"), PDFObject::createName("DeviceCMYK") }));

    // A base color for a colored pattern is ignored, not refused
    QVERIFY2(given.execute(PDFContentGroupCommands::createSetPatternFill({ given.node(givenKey, Kind::Path) }, false, given.pattern(givenKey, "P0"), base), &errorText), qPrintable(errorText));
    QCOMPARE(given.written(givenKey), QByteArray("1 0 0 rg q /Pattern cs /P0 scn 0 0 10 10 re f Q"));
}

void ContentGroupsTest::patternUncoloredDefault()
{
    // The paint is a pattern already: it has no plain color, the base is black in DeviceGray (the initial color of
    // a page, ISO 32000-2, 8.4.1)
    ContentGroupsFixture fixture(patternDocument("/Pattern cs /P0 scn 0 0 10 10 re f", { Pattern::Colored, Pattern::Uncolored }));
    const Key key = fixture.page();

    QString errorText;
    QVERIFY2(fixture.execute(PDFContentGroupCommands::createSetPatternFill({ fixture.node(key, Kind::Path) }, false, fixture.pattern(key, "P1"), std::nullopt), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), QByteArray("/Pattern cs /P0 scn q /CS1 cs 0 /P1 scn 0 0 10 10 re f Q"));
    QCOMPARE(fixture.resources(key).getObject(Category::ColorSpace, "CS1"), Documents::createArrayObject({ PDFObject::createName("Pattern"), PDFObject::createName("DeviceGray") }));

    // The initial color of the page itself (nothing sets a color): black in DeviceGray, the same content
    ContentGroupsFixture plain(patternDocument("0 0 10 10 re f", { Pattern::Colored, Pattern::Uncolored }));
    const Key plainKey = plain.page();
    QVERIFY2(plain.execute(PDFContentGroupCommands::createSetPatternFill({ plain.node(plainKey, Kind::Path) }, false, plain.pattern(plainKey, "P1"), std::nullopt), &errorText), qPrintable(errorText));
    QCOMPARE(plain.written(plainKey), QByteArray("q /CS1 cs 0 /P1 scn 0 0 10 10 re f Q"));
}

void ContentGroupsTest::patternSpaceReused()
{
    // Two paths with the same uncolored pattern and the same base space: one entry of /ColorSpace
    ContentGroupsFixture fixture(patternDocument("1 0 0 rg 0 0 10 10 re f 20 0 10 10 re f", { Pattern::Colored, Pattern::Uncolored }));
    const Key key = fixture.page();

    QString errorText;
    QVERIFY2(fixture.execute(PDFContentGroupCommands::createSetPatternFill({ fixture.node(key, Kind::Path, 0), fixture.node(key, Kind::Path, 1) }, false, fixture.pattern(key, "P1"), std::nullopt), &errorText),
             qPrintable(errorText));
    QCOMPARE(fixture.written(key), QByteArray("1 0 0 rg q /CS1 cs 1 0 0 /P1 scn 0 0 10 10 re f Q q /CS1 cs 1 0 0 /P1 scn 20 0 10 10 re f Q"));
    QCOMPARE(count(fixture.resources(key), Category::ColorSpace), size_t(1));
}

void ContentGroupsTest::patternOtherContainer()
{
    // A pattern listed from page 1 for a path of page 4, whose resources have no pattern: the same reference under
    // a new name of page 4; no new object
    ContentGroupsFixture fixture(pagesDocument());
    const Key first = fixture.page(0);
    const Key last = fixture.page(3);
    QVERIFY(first.isValid() && last.isValid());

    const PDFObjectReference pattern = fixture.pattern(first, "PA");
    QVERIFY(pattern.isValid());
    QCOMPARE(count(fixture.resources(last), Category::Pattern), size_t(0));
    const PDFInteger objectNumberBefore = fixture.session()->getNextNewObjectNumber();

    QString errorText;
    QVERIFY2(fixture.execute(PDFContentGroupCommands::createSetPatternFill({ fixture.node(last, Kind::Path) }, false, pattern, std::nullopt), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(last), QByteArray("q /Pattern cs /P1 scn 0 0 10 10 re f Q"));

    const PDFContentResources resources = fixture.resources(last);
    QCOMPARE(count(resources, Category::Pattern), size_t(1));
    QCOMPARE(resources.getObject(Category::Pattern, "P1"), PDFObject::createReference(pattern));
    QCOMPARE(fixture.session()->getNextNewObjectNumber(), objectNumberBefore);

    // Page 1 is untouched
    QCOMPARE(fixture.written(first), QByteArray("0 0 10 10 re f"));
}

void ContentGroupsTest::patternSwitchesFillOn()
{
    // A fill pattern for a path, which is only stroked: the path is filled and stroked (the operator B)
    ContentGroupsFixture fixture(patternDocument("0 0 10 10 re S", { Pattern::Colored }));
    const Key key = fixture.page();

    QString errorText;
    QVERIFY2(fixture.execute(PDFContentGroupCommands::createSetPatternFill({ fixture.node(key, Kind::Path) }, false, fixture.pattern(key, "P0"), std::nullopt), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), QByteArray("q /Pattern cs /P0 scn 0 0 10 10 re B Q"));

    const PDFContentPathPaint paint = fixture.get(fixture.node(key, Kind::Path))->getData().paint;
    QVERIFY(paint.fill && paint.stroke);
}

void ContentGroupsTest::patternOfGroupLeaves()
{
    // A group gives the pattern to its paths (as the appearance); an image inside is left alone; each path of an
    // uncolored pattern keeps its own color as the base
    ContentGroupsFixture fixture(patternDocument("q 1 0 0 rg 0 0 10 10 re f 0 1 0 rg 20 0 10 10 re f /Im1 Do Q", { Pattern::Colored, Pattern::Uncolored }));
    const Key key = fixture.page();
    QVERIFY(fixture.node(key, Kind::Group).isValid());

    QString errorText;
    QVERIFY2(fixture.execute(PDFContentGroupCommands::createSetPatternFill({ fixture.node(key, Kind::Group) }, false, fixture.pattern(key, "P1"), std::nullopt), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), QByteArray("q 1 0 0 rg q /CS1 cs 1 0 0 /P1 scn 0 0 10 10 re f Q 0 1 0 rg q /CS1 cs 0 1 0 /P1 scn 20 0 10 10 re f Q /Im1 Do Q"));
}

void ContentGroupsTest::patternListed()
{
    // Two loaded pages, which share one pattern and have one each: three patterns, the shared one once, in the order
    // of the container keys (the pages) and of the resource names (PA < PS; PB < PS)
    ContentGroupsFixture fixture(pagesDocument());
    const Key first = fixture.page(0);
    const Key second = fixture.page(1);
    QVERIFY(first.isValid() && second.isValid());

    bool isTruncated = true;
    const std::vector<PDFContentPatternInfo> patterns = PDFContentPatterns::list(fixture.session(), &isTruncated);
    QVERIFY(!isTruncated);
    QCOMPARE(patterns.size(), size_t(3));

    QCOMPARE(patterns[0].object, fixture.resource(first, Category::Pattern, "PA"));
    QCOMPARE(patterns[0].kind, PDFContentPatternInfo::Kind::ColoredTiling);
    QCOMPARE(patterns[0].container, first);
    QCOMPARE(patterns[0].resourceName, QByteArray("PA"));

    QCOMPARE(patterns[1].object, fixture.resource(first, Category::Pattern, "PS"));
    QCOMPARE(patterns[1].container, first);
    QCOMPARE(patterns[1].resourceName, QByteArray("PS"));

    QCOMPARE(patterns[2].object, fixture.resource(second, Category::Pattern, "PB"));
    QCOMPARE(patterns[2].kind, PDFContentPatternInfo::Kind::Shading);
    QCOMPARE(patterns[2].shadingType, 2);
    QCOMPARE(patterns[2].container, second);

    // The page, which is not loaded, adds nothing (no walk over the document); after it is loaded, its pattern is listed
    const Key third = fixture.page(2);
    const std::vector<PDFContentPatternInfo> more = PDFContentPatterns::list(fixture.session(), nullptr);
    QCOMPARE(more.size(), size_t(4));
    QCOMPARE(more[3].object, fixture.resource(third, Category::Pattern, "PC"));
    QCOMPARE(more[3].kind, PDFContentPatternInfo::Kind::UncoloredTiling);
}

void ContentGroupsTest::patternListBound()
{
    // MAXIMUM_LISTED_PATTERNS + 5 shading patterns in the resources of one page: the bound is listed, the list says
    // that it is truncated. An entry, which is no pattern (the image), is not listed.
    const size_t patternCount = PDFContentPatterns::MAXIMUM_LISTED_PATTERNS + 5;
    const PDFDocument document = Documents::createDocument("0 0 10 10 re f", [patternCount](PDFDocumentBuilder* builder)
    {
        Documents::DictionaryEntries entries;
        entries.emplace_back("A0", addImage(builder));
        for (size_t i = 0; i < patternCount; ++i)
        {
            entries.emplace_back(QByteArray("P") + QByteArray::number(qulonglong(i)), addPattern(builder, Pattern::Axial));
        }

        PDFDictionaryBuilder resources;
        resources.addEntry(PDFInplaceOrMemoryString("Pattern"), Documents::createDictionaryObject(std::move(entries)));
        return resources;
    });

    ContentGroupsFixture fixture(document);
    QVERIFY(fixture.page().isValid());

    bool isTruncated = false;
    const std::vector<PDFContentPatternInfo> patterns = PDFContentPatterns::list(fixture.session(), &isTruncated);
    QCOMPARE(patterns.size(), PDFContentPatterns::MAXIMUM_LISTED_PATTERNS);
    QVERIFY(isTruncated);
    QVERIFY(std::all_of(patterns.cbegin(), patterns.cend(), [](const PDFContentPatternInfo& info) { return info.kind == PDFContentPatternInfo::Kind::Shading; }));
}

void ContentGroupsTest::patternRefusals()
{
    ContentGroupsFixture fixture(patternDocument("0 0 10 10 re f /Im1 Do", { Pattern::Colored, Pattern::Uncolored }));
    const Key key = fixture.page();
    const PDFContentNodeReference path = fixture.node(key, Kind::Path);
    const PDFContentNodeReference image = fixture.node(key, Kind::Image);
    const PDFObjectReference colored = fixture.pattern(key, "P0");
    QVERIFY(path.isValid() && image.isValid() && colored.isValid());

    const QByteArray pageBefore = fixture.written(key);
    QString errorText;

    // A reference, which is no pattern: the image; a reference, which names nothing
    const PDFObjectReference imageObject = fixture.resource(key, Category::XObject, "Im1").getReference();
    QVERIFY(!fixture.execute(PDFContentGroupCommands::createSetPatternFill({ path }, false, imageObject, std::nullopt), &errorText));
    QCOMPARE(errorText, QStringLiteral("The object is not a pattern."));
    QVERIFY(!fixture.execute(PDFContentGroupCommands::createSetPatternFill({ path }, false, PDFObjectReference(), std::nullopt), &errorText));
    QCOMPARE(errorText, QStringLiteral("The object is not a pattern."));

    // An image alone: nothing takes a pattern (refused as a command, which changes nothing)
    const PDFContentCommandPointer imageCommand = PDFContentGroupCommands::createSetPatternFill({ image }, false, colored, std::nullopt);
    QVERIFY(!fixture.execute(imageCommand, &errorText));
    QCOMPARE(errorText, QStringLiteral("The objects hold nothing, which this change could change."));
    QVERIFY(imageCommand->isRefusedAsUnchanged());

    // No object at all
    QVERIFY(!fixture.execute(PDFContentGroupCommands::createSetPatternFill({ }, false, colored, std::nullopt), &errorText));
    QCOMPARE(errorText, QStringLiteral("There is no object to change."));

    // The model is unchanged by every refusal
    QCOMPARE(fixture.written(key), pageBefore);
    QVERIFY(!fixture.session()->getUndoStack()->canUndo());

    // The cells (the page of Documents::createTwoTilingPatternsDocument paints with the uncolored pattern /PU, whose
    // cell is "0 0 6 6 re f", and with the colored pattern /PC, whose cell is "1 0 0 rg 0 0 5 5 re f 0 0 1 rg 5 5 5 5
    // re f"; both cells have empty resources of their own)
    ContentGroupsFixture cells(Documents::createTwoTilingPatternsDocument());
    const Key cellsKey = cells.page();
    const PDFObjectReference cellColored = cells.pattern(cellsKey, "PC");
    const PDFObjectReference cellUncolored = cells.pattern(cellsKey, "PU");
    const Key coloredCell = Key::createPatternCell(cellColored);
    const Key uncoloredCell = Key::createPatternCell(cellUncolored);
    QVERIFY(cellColored.isValid() && cellUncolored.isValid());
    QVERIFY(cells.loadContainer(coloredCell));
    QVERIFY(cells.loadContainer(uncoloredCell));
    QVERIFY(cells.session()->getContainer(uncoloredCell)->isColorIgnored());
    QVERIFY(!cells.session()->getContainer(coloredCell)->isColorIgnored());

    const QByteArray coloredBefore = cells.written(coloredCell);
    const QByteArray uncoloredBefore = cells.written(uncoloredCell);

    // A node of the cell of an uncolored pattern (ISO 32000-2, 8.7.3.3: its content sets no color)
    QVERIFY(!cells.execute(PDFContentGroupCommands::createSetPatternFill({ cells.node(uncoloredCell, Kind::Path) }, false, cellColored, std::nullopt), &errorText));
    QCOMPARE(errorText, QStringLiteral("A pattern cannot be used inside of the cell of an uncolored pattern."));

    // A node of the own cell of the pattern: the cell would paint itself
    QVERIFY(!cells.execute(PDFContentGroupCommands::createSetPatternFill({ cells.node(coloredCell, Kind::Path) }, false, cellColored, std::nullopt), &errorText));
    QCOMPARE(errorText, QStringLiteral("A pattern cannot be used inside of its own cell."));

    QCOMPARE(cells.written(coloredCell), coloredBefore);
    QCOMPARE(cells.written(uncoloredCell), uncoloredBefore);
    QVERIFY(!cells.session()->getUndoStack()->canUndo());

    // The other pattern in the cell of the colored pattern is fine (it does not paint that cell); the first path of
    // the cell is filled with "1 0 0 rg", which becomes the base color. The names are the first free ones of the
    // empty resources of the cell (PDFContentResources::allocateName: the prefix and the smallest positive number).
    QVERIFY2(cells.execute(PDFContentGroupCommands::createSetPatternFill({ cells.node(coloredCell, Kind::Path, 0) }, false, cellUncolored, std::nullopt), &errorText), qPrintable(errorText));
    QCOMPARE(cells.written(coloredCell), QByteArray("1 0 0 rg q /CS1 cs 1 0 0 /P1 scn 0 0 5 5 re f Q 0 0 1 rg 5 5 5 5 re f"));
}

void ContentGroupsTest::patternOwnCellThroughForm()
{
    // The walk over the forms and the patterns: the pattern /P0 paints the form /FmA in its cell, the form /FmA
    // paints the form /FmB and itself (a cycle), and /FmB is painted by the cell too (a node shared by two paths).
    // A path of /FmB must not get /P0 (the cell of /P0 would paint itself through /FmB); a path of the page may.
    PDFObjectReference patternReference;
    PDFObjectReference formBReference;
    PDFObjectReference formCReference;
    const PDFDocument document = Documents::createDocument("0 0 10 10 re f /FmB Do /FmC Do", [&patternReference, &formBReference, &formCReference](PDFDocumentBuilder* builder)
    {
        const PDFObject formB = Documents::addStreamObject(builder, { { "Type", PDFObject::createName("XObject") },
                                                                      { "Subtype", PDFObject::createName("Form") },
                                                                      { "BBox", Documents::createIntegerArrayObject({ 0, 0, 10, 10 }) },
                                                                      { "Resources", Documents::createDictionaryObject({ }) } }, "0 0 3 3 re f");
        const PDFObjectReference formAReference = builder->addObject(PDFObject());
        const PDFObject formA = PDFObject::createReference(formAReference);

        PDFDictionaryBuilder formADictionary;
        formADictionary.addEntry(PDFInplaceOrMemoryString("Type"), PDFObject::createName("XObject"));
        formADictionary.addEntry(PDFInplaceOrMemoryString("Subtype"), PDFObject::createName("Form"));
        formADictionary.addEntry(PDFInplaceOrMemoryString("BBox"), Documents::createIntegerArrayObject({ 0, 0, 10, 10 }));
        formADictionary.addEntry(PDFInplaceOrMemoryString("Resources"), Documents::createDictionaryObject({ { "XObject", Documents::createDictionaryObject({ { "FmA", formA }, { "FmB", formB } }) } }));
        builder->setObject(formAReference, PDFObject::createStream(PDFStream(std::move(formADictionary), QByteArray("/FmB Do /FmA Do"))));

        const PDFObject pattern = Documents::addStreamObject(builder, { { "Type", PDFObject::createName("Pattern") },
                                                                        { "PatternType", PDFObject::createInteger(1) },
                                                                        { "PaintType", PDFObject::createInteger(1) },
                                                                        { "TilingType", PDFObject::createInteger(1) },
                                                                        { "BBox", Documents::createIntegerArrayObject({ 0, 0, 10, 10 }) },
                                                                        { "XStep", PDFObject::createInteger(10) },
                                                                        { "YStep", PDFObject::createInteger(10) },
                                                                        { "Resources", Documents::createDictionaryObject({ { "XObject", Documents::createDictionaryObject({ { "FmA", formA }, { "FmB", formB } }) } }) } },
                                                             "/FmA Do /FmB Do");
        // The form /FmC is drawn by the page only: nothing of the pattern paints it
        const PDFObject formC = Documents::addStreamObject(builder, { { "Type", PDFObject::createName("XObject") },
                                                                      { "Subtype", PDFObject::createName("Form") },
                                                                      { "BBox", Documents::createIntegerArrayObject({ 0, 0, 10, 10 }) },
                                                                      { "Resources", Documents::createDictionaryObject({ }) } }, "0 0 4 4 re f");
        patternReference = pattern.getReference();
        formBReference = formB.getReference();
        formCReference = formC.getReference();

        PDFDictionaryBuilder resources;
        resources.addEntry(PDFInplaceOrMemoryString("Pattern"), Documents::createDictionaryObject({ { "P0", pattern } }));
        resources.addEntry(PDFInplaceOrMemoryString("XObject"), Documents::createDictionaryObject({ { "FmB", formB }, { "FmC", formC } }));
        return resources;
    });

    // Only the page and the forms /FmB and /FmC are loaded: the cell and the form /FmA are read by their resources
    ContentGroupsFixture fixture(document);
    const Key key = fixture.page();
    const Key formB = Key::createForm(formBReference);
    const Key formC = Key::createForm(formCReference);
    QVERIFY(key.isValid() && fixture.loadContainer(formB) && fixture.loadContainer(formC));
    QVERIFY(fixture.node(formB, Kind::Path).isValid());

    // The walk ends at the form, which paints itself (one visited set): the form /FmC is not reached, so its path
    // takes the pattern (a walk without the set would run to its depth limit and refuse)
    QString acceptedText;
    QVERIFY2(fixture.execute(PDFContentGroupCommands::createSetPatternFill({ fixture.node(formC, Kind::Path) }, false, patternReference, std::nullopt), &acceptedText), qPrintable(acceptedText));
    QCOMPARE(fixture.written(formC), QByteArray("q /Pattern cs /P1 scn 0 0 4 4 re f Q"));

    QString errorText;
    QVERIFY(!fixture.execute(PDFContentGroupCommands::createSetPatternFill({ fixture.node(formB, Kind::Path) }, false, patternReference, std::nullopt), &errorText));
    QCOMPARE(errorText, QStringLiteral("A pattern cannot be used inside of its own cell."));
    QCOMPARE(fixture.written(formB), QByteArray("0 0 3 3 re f"));

    QVERIFY2(fixture.execute(PDFContentGroupCommands::createSetPatternFill({ fixture.node(key, Kind::Path) }, false, patternReference, std::nullopt), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), QByteArray("q /Pattern cs /P0 scn 0 0 10 10 re f Q /FmB Do /FmC Do"));
}

void ContentGroupsTest::patternUnchanged()
{
    // The path has the pattern already - by the content, and by an override: refused as unchanged, nothing is touched
    ContentGroupsFixture fixture(patternDocument("/Pattern cs /P0 scn 0 0 10 10 re f 1 0 0 rg 20 0 10 10 re f", { Pattern::Colored, Pattern::Uncolored }));
    const Key key = fixture.page();
    const PDFContentNodeReference first = fixture.node(key, Kind::Path, 0);
    const PDFContentNodeReference second = fixture.node(key, Kind::Path, 1);
    const QByteArray before = fixture.written(key);
    QString errorText;

    const PDFContentCommandPointer byContent = PDFContentGroupCommands::createSetPatternFill({ first }, false, fixture.pattern(key, "P0"), std::nullopt);
    QVERIFY(!fixture.execute(byContent, &errorText));
    QVERIFY(byContent->isRefusedAsUnchanged());
    QCOMPARE(fixture.written(key), before);

    QVERIFY2(fixture.execute(PDFContentGroupCommands::createSetPatternFill({ second }, false, fixture.pattern(key, "P1"), std::nullopt), &errorText), qPrintable(errorText));
    const QByteArray after = fixture.written(key);
    const PDFContentCommandPointer byOverride = PDFContentGroupCommands::createSetPatternFill({ second }, false, fixture.pattern(key, "P1"), std::nullopt);
    QVERIFY(!fixture.execute(byOverride, &errorText));
    QVERIFY(byOverride->isRefusedAsUnchanged());
    QCOMPARE(fixture.written(key), after);

    // Both paths, of which one has the pattern: a change of the other one only
    QVERIFY2(fixture.execute(PDFContentGroupCommands::createSetPatternFill({ first, second }, false, fixture.pattern(key, "P0"), std::nullopt), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), QByteArray("/Pattern cs /P0 scn 0 0 10 10 re f 1 0 0 rg q /Pattern cs /P0 scn 20 0 10 10 re f Q"));
}

void ContentGroupsTest::patternMovedAfter()
{
    // The pattern is used by reference, anchored to the page; a later move of the object by (10, 0) copies it with
    // /Matrix x the move (rule R-5 of stage E0: the pattern of the document has no /Matrix, so the copy has
    // [1 0 0 1 10 0]); the original object is unchanged
    ContentGroupsFixture fixture(patternDocument("0 0 10 10 re f", { Pattern::Colored }));
    const Key key = fixture.page();
    const PDFContentNodeReference path = fixture.node(key, Kind::Path);
    const PDFObjectReference pattern = fixture.pattern(key, "P0");
    const PDFObject original = fixture.session()->getObjectByReference(pattern);

    QString errorText;
    QVERIFY2(fixture.execute(PDFContentGroupCommands::createSetPatternFill({ path }, false, pattern, std::nullopt), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.overrideColor(path)->patternObject, PDFObject::createReference(pattern));

    QVERIFY2(fixture.execute(Factory::createTransform({ path }, matrix(1, 0, 0, 1, 10, 0)), &errorText), qPrintable(errorText));
    const std::optional<PDFContentColorValue> moved = fixture.overrideColor(path);
    QVERIFY(moved && moved->patternObject.isReference());
    const PDFObjectReference copy = moved->patternObject.getReference();
    QVERIFY(copy != pattern);
    QCOMPARE(copy.generation, PDFContentEditSession::NEW_OBJECT_GENERATION);

    const PDFObject copyObject = fixture.session()->getNewObject(copy);
    QVERIFY(copyObject.isStream());
    QCOMPARE(copyObject.getStream()->getDictionary()->get("Matrix"), Documents::createNumberArrayObject({ 1, 0, 0, 1, 10, 0 }));
    QCOMPARE(fixture.session()->getObjectByReference(pattern), original);
    QVERIFY(!original.getStream()->getDictionary()->hasKey("Matrix"));
}

void ContentGroupsTest::patternUndoRedoJson()
{
    const QByteArray content = "1 0 0 rg 0 0 10 10 re f";
    ContentGroupsFixture fixture(patternDocument(content, { Pattern::Colored, Pattern::Uncolored }));
    const Key key = fixture.page();
    const PDFContentNodeReference path = fixture.node(key, Kind::Path);

    const PDFContentCommandPointer command = PDFContentGroupCommands::createSetPatternFill({ path }, false, fixture.pattern(key, "P1"), std::nullopt);
    QCOMPARE(command->getType(), QByteArray("set_pattern_fill"));
    QCOMPARE(command->getText(), QStringLiteral("Set Pattern Fill"));
    QCOMPARE(PDFContentGroupCommands::createSetPatternFill({ path }, true, fixture.pattern(key, "P1"), std::nullopt)->getText(), QStringLiteral("Set Pattern Stroke"));

    QString errorText;
    QVERIFY2(fixture.execute(command, &errorText), qPrintable(errorText));
    const QByteArray applied = "1 0 0 rg q /CS1 cs 1 0 0 /P1 scn 0 0 10 10 re f Q";
    QCOMPARE(fixture.written(key), applied);
    QCOMPARE(command->getPageIndex(), PDFInteger(0));

    // Undo gives the content of the document, redo the changed one
    QVERIFY(fixture.session()->undo().has_value());
    QCOMPARE(fixture.written(key), content);
    QVERIFY(fixture.session()->redo().has_value());
    QCOMPARE(fixture.written(key), applied);

    // The script: the pattern by its name of the resources of the document
    const QJsonObject json = command->toJson();
    QCOMPARE(json.value("type").toString(), QStringLiteral("set_pattern_fill"));
    QCOMPARE(json.value("pattern").toString(), QStringLiteral("/P1"));
    QCOMPARE(json.value("stroke").toBool(true), false);
    QCOMPARE(json.value("ids").toArray().size(), 1);
    QVERIFY(!json.contains("patternOf") && !json.contains("base") && !json.contains("new"));

    ContentGroupsFixture replay(patternDocument(content, { Pattern::Colored, Pattern::Uncolored }));
    const Key replayKey = replay.page();
    std::vector<QString> errors;
    const PDFContentCommandPointer read = Factory::fromJson(json, replay.session(), QStringLiteral("operations.items[0]"), &errors);
    QVERIFY2(read && errors.empty(), errors.empty() ? "no command" : qPrintable(errors.front()));
    QVERIFY2(replay.execute(read, &errorText), qPrintable(errorText));
    QCOMPARE(replay.written(replayKey), applied);
    QCOMPARE(read->toJson(), json);

    // A pattern of another page: the script names the page, whose resources have it ("patternOf")
    ContentGroupsFixture pages(pagesDocument());
    const Key first = pages.page(0);
    const Key last = pages.page(3);
    const PDFContentCommandPointer other = PDFContentGroupCommands::createSetPatternFill({ pages.node(last, Kind::Path) }, false, pages.pattern(first, "PA"), std::nullopt);
    QVERIFY2(pages.execute(other, &errorText), qPrintable(errorText));
    const QJsonObject otherJson = other->toJson();
    QCOMPARE(otherJson.value("pattern").toString(), QStringLiteral("/PA"));
    QCOMPARE(otherJson.value("patternOf").toString(), QStringLiteral("p1:%1").arg(pages.session()->getContainer(first)->getRoot()->getId().value));

    ContentGroupsFixture pagesReplay(pagesDocument());
    QVERIFY(pagesReplay.page(0).isValid());
    const Key replayLast = pagesReplay.page(3);
    errors.clear();
    const PDFContentCommandPointer otherRead = Factory::fromJson(otherJson, pagesReplay.session(), QStringLiteral("operations.items[0]"), &errors);
    QVERIFY2(otherRead && errors.empty(), errors.empty() ? "no command" : qPrintable(errors.front()));
    QVERIFY2(pagesReplay.execute(otherRead, &errorText), qPrintable(errorText));
    QCOMPARE(pagesReplay.written(replayLast), pages.written(last));
}

void ContentGroupsTest::patternJsonRefusals()
{
    ContentGroupsFixture fixture(patternDocument("0 0 10 10 re f", { Pattern::Colored }));
    const Key key = fixture.page();
    const PDFContentNodeReference path = fixture.node(key, Kind::Path);

    QString errorText;
    const PDFContentCommandPointer command = PDFContentGroupCommands::createSetPatternFill({ path }, false, fixture.pattern(key, "P0"), std::nullopt);
    QVERIFY2(fixture.execute(command, &errorText), qPrintable(errorText));
    QVERIFY(fixture.session()->undo().has_value());
    const QJsonObject json = command->toJson();

    QJsonObject unknownName = json;
    unknownName.insert("pattern", QStringLiteral("/Nothing"));
    QJsonObject noSolidus = json;
    noSolidus.insert("pattern", QStringLiteral("P0"));
    QJsonObject notText = json;
    notText.insert("pattern", 5);
    QJsonObject neither = json;
    neither.remove("pattern");
    QJsonObject both = json;
    both.insert("new", QStringLiteral("axial"));
    QJsonObject wrongNew = neither;
    wrongNew.insert("new", QStringLiteral("mesh"));
    QJsonObject wrongStroke = json;
    wrongStroke.insert("stroke", 1);
    QJsonObject unknownKey = json;
    unknownKey.insert("color", QStringLiteral("red"));
    QJsonObject wrongBase = json;
    wrongBase.insert("base", QStringLiteral("red"));

    for (const QJsonObject& wrong : { unknownName, noSolidus, notText, neither, both, wrongNew, wrongStroke, unknownKey, wrongBase })
    {
        std::vector<QString> errors;
        QVERIFY(Factory::fromJson(wrong, fixture.session(), QStringLiteral("operations.items[0]"), &errors) == nullptr);
        QVERIFY(!errors.empty() && errors.front().startsWith(QStringLiteral("operations.items[0]")));
    }

    // The valid one is read
    std::vector<QString> errors;
    QVERIFY(Factory::fromJson(json, fixture.session(), QStringLiteral("operations.items[0]"), &errors) != nullptr);
    QVERIFY(errors.empty());

    // The base color is a color of a script as "fill" of set_color is one, read by the ONE reader of
    // PDFContentJson (readSpaceColor): the same object gives the same error under its own key
    const QString expectedName = QStringLiteral("The name of a color space is expected: \"DeviceGray\", \"DeviceRGB\", \"DeviceCMYK\" or \"/<resource name>\".");
    const std::vector<std::pair<QJsonValue, QString>> colors = {
        { QJsonValue(QStringLiteral("red")), QStringLiteral(": A color { \"space\": ..., \"components\": [...] } is expected.") },
        { QJsonObject{ { "space", QStringLiteral("/Nope") }, { "components", QJsonArray{ 1 } } }, QStringLiteral(".space: The color space “/Nope” is not a color space of the resources of the content.") },
        { QJsonObject{ { "space", QStringLiteral("CMYK") }, { "components", QJsonArray{ 0, 0, 0, 1 } } }, QStringLiteral(".space: ") + expectedName },
        { QJsonObject{ { "space", QStringLiteral("DeviceCMYK") }, { "components", QStringLiteral("x") } }, QStringLiteral(".components: A list of at most 32 numbers is expected.") } };
    for (const auto& [color, text] : colors)
    {
        QJsonObject pattern = json;
        pattern.insert("base", color);
        errors.clear();
        QVERIFY(Factory::fromJson(pattern, fixture.session(), QStringLiteral("operations.items[0]"), &errors) == nullptr);
        QVERIFY(!errors.empty());
        QCOMPARE(errors.front(), QStringLiteral("operations.items[0].base") + text);

        const QJsonObject setColor{ { "type", QStringLiteral("set_color") }, { "ids", json.value("ids") }, { "fill", color } };
        errors.clear();
        QVERIFY(Factory::fromJson(setColor, fixture.session(), QStringLiteral("operations.items[0]"), &errors) == nullptr);
        QVERIFY(!errors.empty());
        QCOMPARE(errors.front(), QStringLiteral("operations.items[0].fill") + text);
    }
}

void ContentGroupsTest::usesLoaded()
{
    // Contract 8, "The number of uses": page 1 draws the form twice, page 2 once, both loaded - N = 3, exact, the pages
    // 1 and 2 (the indices 0 and 1)
    ContentGroupsFixture fixture(formsDocument({ "/Fm0 Do /Fm0 Do", "/Fm0 Do" }, [](PDFDocumentBuilder* builder)
    {
        return Documents::DictionaryEntries{ { "Fm0", addForm(builder, "0 0 5 5 re f") } };
    }));
    const Key first = fixture.page(0);
    const Key second = fixture.page(1);
    QVERIFY(first.isValid() && second.isValid());
    const PDFObjectReference form = formOf(fixture, first, "Fm0");
    QVERIFY(form.isValid());

    const PDFContentSharedOwnersPointer owners = PDFContentSharedContent::collectOwners(fixture.session()->getDocument(), fixture.session()->getReplacedObjectsRevision(), nullptr);
    QVERIFY(owners && owners->isComplete);
    const PDFContentSharedUses uses = PDFContentSharedContent::getUses(fixture.session(), owners.get(), form);
    QCOMPARE(uses.count, PDFInteger(3));
    QVERIFY(uses.isExact);
    QVERIFY(uses.pages == std::vector<PDFInteger>({ 0, 1 }));

    // An object, which is no form and no pattern, has no uses; a null document has no owners
    QCOMPARE(PDFContentSharedContent::getUses(fixture.session(), owners.get(), first.reference).count, PDFInteger(0));
    QVERIFY(!PDFContentSharedContent::collectOwners(nullptr, 0, nullptr));
}

void ContentGroupsTest::usesNotLoaded()
{
    // Only page 1 is loaded. With the owners of the document: its two uses counted exactly and the page 2 once -
    // N = 3, not exact (a lower bound), the pages 1 and 2. Before the owners arrive: N = 2, not exact, page 1.
    ContentGroupsFixture fixture(formsDocument({ "/Fm0 Do /Fm0 Do", "/Fm0 Do /Fm0 Do" }, [](PDFDocumentBuilder* builder)
    {
        return Documents::DictionaryEntries{ { "Fm0", addForm(builder, "0 0 5 5 re f") } };
    }));
    const Key first = fixture.page(0);
    QVERIFY(first.isValid());
    const PDFObjectReference form = formOf(fixture, first, "Fm0");

    const PDFContentSharedUses before = PDFContentSharedContent::getUses(fixture.session(), nullptr, form);
    QCOMPARE(before.count, PDFInteger(2));
    QVERIFY(!before.isExact);
    QVERIFY(before.pages == std::vector<PDFInteger>({ 0 }));

    const PDFContentSharedOwnersPointer owners = PDFContentSharedContent::collectOwners(fixture.session()->getDocument(), fixture.session()->getReplacedObjectsRevision(), nullptr);
    QVERIFY(owners);
    const PDFContentSharedUses uses = PDFContentSharedContent::getUses(fixture.session(), owners.get(), form);
    QCOMPARE(uses.count, PDFInteger(3));
    QVERIFY(!uses.isExact);
    QVERIFY(uses.pages == std::vector<PDFInteger>({ 0, 1 }));
}

void ContentGroupsTest::usesSharedOwner()
{
    // The form /F is drawn by the form /G, which the pages 2 and 3 draw; only page 1 is loaded and does not use it:
    // the owner /G counts once (not once per page) - N = 1, the pages 2 and 3
    PDFDocumentBuilder builder;
    const PDFObject form = addForm(&builder, "0 0 5 5 re f");
    const PDFObjectReference inner = form.getReference();
    const PDFObject outer = addForm(&builder, "/F Do", { { "Resources", Documents::createDictionaryObject({ { "XObject", Documents::createDictionaryObject({ { "F", form } }) } }) } });
    for (int pageIndex = 0; pageIndex < 3; ++pageIndex)
    {
        // Page 1 names no form in its resources
        Documents::DictionaryEntries resources;
        if (pageIndex > 0)
        {
            resources.emplace_back("XObject", Documents::createDictionaryObject({ { "G", outer } }));
        }
        builder.mergeTo(builder.appendPage(QRectF(0, 0, Documents::PAGE_SIZE, Documents::PAGE_SIZE)),
                        Documents::createDictionaryObject({ { "Contents", Documents::addStreamObject(&builder, Documents::DictionaryEntries(), pageIndex > 0 ? "/G Do" : "0 0 1 1 re f") },
                                                            { "Resources", Documents::createDictionaryObject(std::move(resources)) } }));
    }
    ContentGroupsFixture fixture(builder.build());
    QVERIFY(fixture.page(0).isValid());

    const PDFContentSharedOwnersPointer owners = PDFContentSharedContent::collectOwners(fixture.session()->getDocument(), fixture.session()->getReplacedObjectsRevision(), nullptr);
    QVERIFY(owners);
    const PDFContentSharedUses uses = PDFContentSharedContent::getUses(fixture.session(), owners.get(), inner);
    QCOMPARE(uses.count, PDFInteger(1));
    QVERIFY(!uses.isExact);
    QVERIFY(uses.pages == std::vector<PDFInteger>({ 1, 2 }));
}

void ContentGroupsTest::usesAppearance()
{
    // An appearance stream of an annotation draws the form, and so does page 1 (loaded) once: N = 2; the appearance
    // stream is no container of the editor, so the number is never exact (ISO 32000-2, 12.5.5)
    PDFObject form;
    ContentGroupsFixture fixture(formsDocument({ "/Fm0 Do" }, [&form](PDFDocumentBuilder* builder)
    {
        form = addForm(builder, "0 0 5 5 re f");
        return Documents::DictionaryEntries{ { "Fm0", form } };
    }, [&form](PDFDocumentBuilder* builder, PDFObjectReference page)
    {
        const PDFObject appearance = addForm(builder, "/Fm0 Do", { { "Resources", Documents::createDictionaryObject({ { "XObject", Documents::createDictionaryObject({ { "Fm0", form } }) } }) } });
        const PDFObject annotation = Documents::addObject(builder, Documents::createDictionaryObject({ { "Type", PDFObject::createName("Annot") },
                                                                                                       { "Subtype", PDFObject::createName("Square") },
                                                                                                       { "Rect", Documents::createIntegerArrayObject({ 10, 10, 20, 20 }) },
                                                                                                       { "AP", Documents::createDictionaryObject({ { "N", appearance } }) } }));
        builder->mergeTo(page, Documents::createDictionaryObject({ { "Annots", Documents::createArrayObject({ annotation }) } }));
    }));
    QVERIFY(fixture.page(0).isValid());

    const PDFContentSharedOwnersPointer owners = PDFContentSharedContent::collectOwners(fixture.session()->getDocument(), fixture.session()->getReplacedObjectsRevision(), nullptr);
    QVERIFY(owners);
    const PDFContentSharedUses uses = PDFContentSharedContent::getUses(fixture.session(), owners.get(), form.getReference());
    QCOMPARE(uses.count, PDFInteger(2));
    QVERIFY(!uses.isExact);
    QVERIFY(uses.pages == std::vector<PDFInteger>({ 0 }));
}

void ContentGroupsTest::usesOwnersCycle()
{
    // A form, which names itself in its resources: the collection of the owners ends (one visited set), and the form
    // is one owner of itself beside the page
    PDFObjectReference self;
    ContentGroupsFixture fixture(formsDocument({ "/S Do" }, [&self](PDFDocumentBuilder* builder)
    {
        self = builder->addObject(PDFObject());
        PDFDictionaryBuilder dictionary;
        dictionary.addEntry(PDFInplaceOrMemoryString("Type"), PDFObject::createName("XObject"));
        dictionary.addEntry(PDFInplaceOrMemoryString("Subtype"), PDFObject::createName("Form"));
        dictionary.addEntry(PDFInplaceOrMemoryString("BBox"), Documents::createIntegerArrayObject({ 0, 0, 10, 10 }));
        dictionary.addEntry(PDFInplaceOrMemoryString("Resources"), Documents::createDictionaryObject({ { "XObject", Documents::createDictionaryObject({ { "S", PDFObject::createReference(self) } }) } }));
        builder->setObject(self, PDFObject::createStream(PDFStream(std::move(dictionary), QByteArray("0 0 3 3 re f /S Do"))));
        return Documents::DictionaryEntries{ { "S", PDFObject::createReference(self) } };
    }));
    const Key page = fixture.page(0);
    QVERIFY(page.isValid());

    const PDFContentSharedOwnersPointer owners = PDFContentSharedContent::collectOwners(fixture.session()->getDocument(), fixture.session()->getReplacedObjectsRevision(), nullptr);
    QVERIFY(owners && owners->isComplete);
    const auto it = owners->owners.find(self);
    QVERIFY(it != owners->owners.cend());
    QCOMPARE(it->second.size(), size_t(2));
    int selfOwners = 0;
    int pageOwners = 0;
    for (const PDFContentSharedOwners::Owner& owner : it->second)
    {
        selfOwners += owner.container == Key::createForm(self) ? 1 : 0;
        pageOwners += owner.container == page ? 1 : 0;
    }
    QCOMPARE(selfOwners, 1);
    QCOMPARE(pageOwners, 1);

    // The page once and the form itself once
    QCOMPARE(PDFContentSharedContent::getUses(fixture.session(), owners.get(), self).count, PDFInteger(2));
}

void ContentGroupsTest::usesNewObject()
{
    // A form, which is a new object of the session (the unique copy of a use), has no owner in the document: its
    // number is exact without the owners; the original keeps the other use
    ContentGroupsFixture fixture(formsDocument({ "/Fm0 Do /Fm0 Do" }, [](PDFDocumentBuilder* builder)
    {
        return Documents::DictionaryEntries{ { "Fm0", addForm(builder, "0 0 5 5 re f") } };
    }));
    const Key key = fixture.page();
    const PDFObjectReference form = formOf(fixture, key, "Fm0");
    const PDFContentNodeReference use = fixture.node(key, Kind::FormUse, 0);

    QString errorText;
    QVERIFY2(fixture.execute(PDFContentGroupCommands::createMakeFormUnique(use), &errorText), qPrintable(errorText));
    const PDFObjectReference copy = fixture.get(use)->getData().xobject;
    QVERIFY(copy != form);
    QCOMPARE(copy.generation, PDFContentEditSession::NEW_OBJECT_GENERATION);

    const PDFContentSharedUses copyUses = PDFContentSharedContent::getUses(fixture.session(), nullptr, copy);
    QCOMPARE(copyUses.count, PDFInteger(1));
    QVERIFY(copyUses.isExact);
    QVERIFY(copyUses.pages == std::vector<PDFInteger>({ 0 }));

    const PDFContentSharedOwnersPointer owners = PDFContentSharedContent::collectOwners(fixture.session()->getDocument(), fixture.session()->getReplacedObjectsRevision(), nullptr);
    const PDFContentSharedUses formUses = PDFContentSharedContent::getUses(fixture.session(), owners.get(), form);
    QCOMPARE(formUses.count, PDFInteger(1));
    QVERIFY(formUses.isExact);
}

void ContentGroupsTest::uniqueCopiesKeys()
{
    // Contract 8, MakeFormUnique: every key by value - /Resources 7 0 R and /OC 8 0 R stay those references, /Group and
    // /Matrix are copied -, the same encoded bytes with /Filter; no /PieceInfo and no /LastModified
    PDFObject resources;
    PDFObject layer;
    const QByteArray encoded = qCompress(QByteArray("0 0 5 5 re f")).mid(4);
    ContentGroupsFixture fixture(formsDocument({ "/Fm0 Do" }, [&resources, &layer, &encoded](PDFDocumentBuilder* builder)
    {
        resources = Documents::addObject(builder, Documents::createDictionaryObject({ }));
        layer = Documents::addObject(builder, Documents::createDictionaryObject({ { "Type", PDFObject::createName("OCG") }, { "Name", PDFObject::createString("L") } }));
        return Documents::DictionaryEntries{ { "Fm0", Documents::addStreamObject(builder, { { "Type", PDFObject::createName("XObject") },
                                                                                            { "Subtype", PDFObject::createName("Form") },
                                                                                            { "BBox", Documents::createIntegerArrayObject({ 0, 0, 10, 10 }) },
                                                                                            { "Matrix", Documents::createIntegerArrayObject({ 1, 0, 0, 1, 5, 5 }) },
                                                                                            { "Resources", resources },
                                                                                            { "Group", Documents::createDictionaryObject({ { "S", PDFObject::createName("Transparency") } }) },
                                                                                            { "OC", layer },
                                                                                            { "PieceInfo", Documents::createDictionaryObject({ }) },
                                                                                            { "LastModified", PDFObject::createString("D:2026") },
                                                                                            { "Filter", PDFObject::createName("FlateDecode") } }, encoded) } };
    }));
    const Key key = fixture.page();
    QVERIFY(key.isValid());
    const PDFObjectReference form = formOf(fixture, key, "Fm0");
    const PDFObject original = fixture.session()->getObjectByReference(form);
    const PDFContentNodeReference use = fixture.node(key, Kind::FormUse);

    QString errorText;
    QVERIFY2(fixture.execute(PDFContentGroupCommands::createMakeFormUnique(use), &errorText), qPrintable(errorText));
    const PDFObject copy = fixture.session()->getObjectByReference(fixture.get(use)->getData().xobject);
    const PDFDictionary* dictionary = formDictionary(copy);
    QVERIFY(dictionary);
    QCOMPARE(dictionary->get("Type"), PDFObject::createName("XObject"));
    QCOMPARE(dictionary->get("Subtype"), PDFObject::createName("Form"));
    QCOMPARE(dictionary->get("BBox"), Documents::createIntegerArrayObject({ 0, 0, 10, 10 }));
    QCOMPARE(dictionary->get("Matrix"), Documents::createIntegerArrayObject({ 1, 0, 0, 1, 5, 5 }));
    QCOMPARE(dictionary->get("Resources"), resources);
    QCOMPARE(dictionary->get("Group"), Documents::createDictionaryObject({ { "S", PDFObject::createName("Transparency") } }));
    QCOMPARE(dictionary->get("OC"), layer);
    QCOMPARE(dictionary->get("Filter"), PDFObject::createName("FlateDecode"));
    QVERIFY(!dictionary->hasKey("PieceInfo") && !dictionary->hasKey("LastModified"));
    QCOMPARE(*copy.getStream()->getContent(), encoded);

    // The original is the object of the document, unchanged
    QCOMPARE(fixture.session()->getObjectByReference(form), original);
    QVERIFY(fixture.session()->getReplacedObject(form).isNull());
}

void ContentGroupsTest::uniqueStripsTags()
{
    // A form with /StructParents (ISO 32000-2, 14.7.5.4: the key of the parent tree for the content of this very
    // object): the copy has no /StructParents and no MCID - "/P << /MCID 0 >> BDC" is "/P BMC", a property list with
    // another key keeps it, a layer wrapper is untouched; the structure model is the same object
    const QByteArray content = "/P << /MCID 0 >> BDC 0 0 1 1 re f EMC /Span << /MCID 1 /ActualText (x) >> BDC 2 0 1 1 re f EMC /OC /MC0 BDC 4 0 1 1 re f EMC";
    ContentGroupsFixture fixture(formsDocument({ "/Fm0 Do" }, [&content](PDFDocumentBuilder* builder)
    {
        const PDFObject layer = Documents::addObject(builder, Documents::createDictionaryObject({ { "Type", PDFObject::createName("OCG") }, { "Name", PDFObject::createString("L") } }));
        return Documents::DictionaryEntries{ { "Fm0", addForm(builder, content, { { "StructParents", PDFObject::createInteger(3) },
                                                                                  { "Resources", Documents::createDictionaryObject({ { "Properties", Documents::createDictionaryObject({ { "MC0", layer } }) } }) } }) } };
    }));
    const Key key = fixture.page();
    QVERIFY(key.isValid());
    const PDFObjectReference form = formOf(fixture, key, "Fm0");
    QVERIFY(fixture.loadContainer(Key::createForm(form)));
    fixture.session()->loadStructure(nullptr);
    const PDFContentStructureModelPointer structure = fixture.session()->getStructure();
    const PDFContentNodeReference use = fixture.node(key, Kind::FormUse);

    QString errorText;
    QVERIFY2(fixture.execute(PDFContentGroupCommands::createMakeFormUnique(use), &errorText), qPrintable(errorText));
    const PDFObject copy = fixture.session()->getObjectByReference(fixture.get(use)->getData().xobject);
    const PDFDictionary* dictionary = formDictionary(copy);
    QVERIFY(dictionary);
    QVERIFY(!dictionary->hasKey("StructParents") && !dictionary->hasKey("Filter"));
    QCOMPARE(Documents::tokens(*copy.getStream()->getContent()),
             Documents::tokens("/P BMC 0 0 1 1 re f EMC /Span << /ActualText (x) >> BDC 2 0 1 1 re f EMC /OC /MC0 BDC 4 0 1 1 re f EMC"));
    QCOMPARE(dictionary->get("Length"), PDFObject::createInteger(copy.getStream()->getContent()->size()));
    QVERIFY(fixture.session()->getStructure() == structure);

    // The original keeps its key and its content
    const PDFObject original = fixture.session()->getObjectByReference(form);
    QCOMPARE(formDictionary(original)->get("StructParents"), PDFObject::createInteger(3));
    QCOMPARE(*original.getStream()->getContent(), content);
}

void ContentGroupsTest::uniqueUse()
{
    // The first of two uses: it draws the new object under a new name, the other use keeps the old name and the old
    // form. A page with one use only: the old name is used by nothing and the writer drops it.
    ContentGroupsFixture fixture(formsDocument({ "q 1 0 0 1 10 10 cm /Fm0 Do Q /Fm0 Do", "/Fm0 Do" }, [](PDFDocumentBuilder* builder)
    {
        return Documents::DictionaryEntries{ { "Fm0", addForm(builder, "0 0 5 5 re f") } };
    }));
    const Key first = fixture.page(0);
    const Key second = fixture.page(1);
    QVERIFY(first.isValid() && second.isValid());
    const PDFObjectReference form = formOf(fixture, first, "Fm0");

    QString errorText;
    const PDFContentNodeReference use = fixture.node(first, Kind::FormUse, 0);
    QVERIFY2(fixture.execute(PDFContentGroupCommands::createMakeFormUnique(use), &errorText), qPrintable(errorText));
    const PDFObjectReference copy = fixture.get(use)->getData().xobject;
    QCOMPARE(fixture.written(first), QByteArray("q 1 0 0 1 10 10 cm /Fm1 Do Q /Fm0 Do"));
    QCOMPARE(fixture.resources(first).getObject(Category::XObject, "Fm1"), PDFObject::createReference(copy));
    QCOMPARE(fixture.resources(first).getObject(Category::XObject, "Fm0"), PDFObject::createReference(form));
    QVERIFY(fixture.get(fixture.node(first, Kind::FormUse, 1))->getData().xobject == form);

    const PDFContentNodeReference single = fixture.node(second, Kind::FormUse, 0);
    QVERIFY2(fixture.execute(PDFContentGroupCommands::createMakeFormUnique(single), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(second), QByteArray("/Fm1 Do"));
    QCOMPARE(fixture.resources(second).getObject(Category::XObject, "Fm1"), PDFObject::createReference(fixture.get(single)->getData().xobject));

    // Rule R-4 of stage E0: a name of the resources of the document is never taken away (a form without /Resources of
    // its own may use it) - the old entry stays, used by nothing of this content
    QCOMPARE(count(fixture.resources(second), Category::XObject), size_t(2));
    QCOMPARE(fixture.resources(second).getObject(Category::XObject, "Fm0"), PDFObject::createReference(form));
    QVERIFY(fixture.get(single)->getData().xobject != copy);
}

void ContentGroupsTest::uniqueNested()
{
    // Only this level becomes unique: the copy names the same nested form /H
    PDFObject nested;
    ContentGroupsFixture fixture(formsDocument({ "/Fm0 Do" }, [&nested](PDFDocumentBuilder* builder)
    {
        nested = addForm(builder, "0 0 2 2 re f");
        return Documents::DictionaryEntries{ { "Fm0", addForm(builder, "/H Do", { { "Resources", Documents::createDictionaryObject({ { "XObject", Documents::createDictionaryObject({ { "H", nested } }) } }) } }) } };
    }));
    const Key key = fixture.page();
    QVERIFY(key.isValid());
    const PDFContentNodeReference use = fixture.node(key, Kind::FormUse);
    const PDFInteger objectNumberBefore = fixture.session()->getNextNewObjectNumber();

    QString errorText;
    QVERIFY2(fixture.execute(PDFContentGroupCommands::createMakeFormUnique(use), &errorText), qPrintable(errorText));
    const PDFDictionary* dictionary = formDictionary(fixture.session()->getObjectByReference(fixture.get(use)->getData().xobject));
    QVERIFY(dictionary);
    QCOMPARE(dictionary->get("Resources"), Documents::createDictionaryObject({ { "XObject", Documents::createDictionaryObject({ { "H", nested } }) } }));

    // One new object: the copy of the form itself (no copy of /H, no copy of the resources)
    QCOMPARE(fixture.session()->getNextNewObjectNumber(), objectNumberBefore + 1);
}

void ContentGroupsTest::uniqueRefusals()
{
    // Refused with the texts of contract 8, the model unchanged: an image; a form, whose container has a change,
    // which is not applied; a form with /StructParents, whose container is not loaded (its tagged content cannot be
    // written anew)
    ContentGroupsFixture fixture(formsDocument({ "/Im1 Do /Fm0 Do /Fm1 Do" }, [](PDFDocumentBuilder* builder)
    {
        return Documents::DictionaryEntries{ { "Im1", addImage(builder) },
                                             { "Fm0", addForm(builder, "0 0 5 5 re f") },
                                             { "Fm1", addForm(builder, "/P << /MCID 0 >> BDC 0 0 1 1 re f EMC", { { "StructParents", PDFObject::createInteger(3) } }) } };
    }));
    const Key key = fixture.page();
    QVERIFY(key.isValid());
    const Key changed = Key::createForm(formOf(fixture, key, "Fm0"));
    const Key tagged = Key::createForm(formOf(fixture, key, "Fm1"));
    QVERIFY(fixture.loadContainer(changed));
    QVERIFY(!fixture.session()->getContainer(tagged));

    QString errorText;
    QVERIFY2(fixture.execute(Factory::createTransform({ fixture.node(changed, Kind::Path) }, QTransform::fromTranslate(1.0, 0.0)), &errorText), qPrintable(errorText));
    const QByteArray before = fixture.written(key);
    const size_t undoBefore = fixture.session()->getUndoStack()->getCount();
    const PDFInteger objectNumberBefore = fixture.session()->getNextNewObjectNumber();

    QVERIFY(!fixture.execute(PDFContentGroupCommands::createMakeFormUnique(fixture.node(key, Kind::Image)), &errorText));
    QCOMPARE(errorText, QStringLiteral("The object is not a form XObject."));
    QVERIFY(!fixture.execute(PDFContentGroupCommands::createMakeFormUnique(fixture.node(key, Kind::FormUse, 0)), &errorText));
    QCOMPARE(errorText, QStringLiteral("The content of the form was changed. Apply or undo the changes inside of it before this use gets its own copy."));
    QVERIFY(!fixture.execute(PDFContentGroupCommands::createMakeFormUnique(fixture.node(key, Kind::FormUse, 1)), &errorText));
    QCOMPARE(errorText, QStringLiteral("The form has tagged content, which cannot be read whole; a copy would break the structure of the document."));

    QCOMPARE(fixture.written(key), before);
    QCOMPARE(fixture.session()->getUndoStack()->getCount(), undoBefore);
    QCOMPARE(fixture.session()->getNextNewObjectNumber(), objectNumberBefore);
}

void ContentGroupsTest::uniqueReadOnlyAfter()
{
    // Owner 2026-12-05: a form created in the session stays read-only until the changes are applied - the container
    // of the copy has the issue PastedForm, and a command inside of it is refused
    ContentGroupsFixture fixture(formsDocument({ "/Fm0 Do /Fm0 Do" }, [](PDFDocumentBuilder* builder)
    {
        return Documents::DictionaryEntries{ { "Fm0", addForm(builder, "0 0 5 5 re f") } };
    }));
    const Key key = fixture.page();
    const PDFContentNodeReference use = fixture.node(key, Kind::FormUse, 0);

    QString errorText;
    QVERIFY2(fixture.execute(PDFContentGroupCommands::createMakeFormUnique(use), &errorText), qPrintable(errorText));
    const Key copy = Key::createForm(fixture.get(use)->getData().xobject);
    QVERIFY(fixture.session()->getContainer(copy) || fixture.loadContainer(copy));

    const PDFContentContainerPointer container = fixture.session()->getContainer(copy);
    QVERIFY(container && container->isReadOnly());
    bool isNewObjectIssue = false;
    for (const PDFContentIssue& issue : container->getIssues())
    {
        isNewObjectIssue = isNewObjectIssue || issue.kind == PDFContentIssue::Kind::PastedForm;
    }
    QVERIFY(isNewObjectIssue);

    // Its content is shown (the path of the form is there), a command inside is refused and changes nothing
    const PDFContentNodeReference path = fixture.node(copy, Kind::Path);
    QVERIFY(path.isValid());
    QCOMPARE(fixture.get(path)->getBoundingBox(), QRectF(0.0, 0.0, 5.0, 5.0));
    const size_t undoBefore = fixture.session()->getUndoStack()->getCount();
    QVERIFY(!fixture.execute(Factory::createDelete({ path }), &errorText));
    QCOMPARE(fixture.session()->getUndoStack()->getCount(), undoBefore);
    QVERIFY(fixture.session()->getContainer(copy) == container);

    // After the write and a new session the copy is a form of the document as any other: its container is editable
    // and a Delete inside is taken; the other use still draws the old form
    PDFContentWriteResult result;
    const PDFDocumentPointer written = fixture.writePagePreview(&result);
    QVERIFY(written);
    ContentGroupsFixture reopened(*written);
    const Key reopenedKey = reopened.page();
    QVERIFY(reopenedKey.isValid());
    const PDFContentNodeReference reopenedUse = reopened.node(reopenedKey, Kind::FormUse, 0);
    const PDFContentNodeReference otherUse = reopened.node(reopenedKey, Kind::FormUse, 1);
    QVERIFY(reopenedUse.isValid() && otherUse.isValid());
    QVERIFY(reopened.get(reopenedUse)->getData().xobject != reopened.get(otherUse)->getData().xobject);

    const Key reopenedCopy = Key::createForm(reopened.get(reopenedUse)->getData().xobject);
    QVERIFY(reopened.session()->getContainer(reopenedCopy) || reopened.loadContainer(reopenedCopy));
    const PDFContentContainerPointer reopenedContainer = reopened.session()->getContainer(reopenedCopy);
    QVERIFY(reopenedContainer && !reopenedContainer->isReadOnly());
    for (const PDFContentIssue& issue : reopenedContainer->getIssues())
    {
        QVERIFY(issue.kind != PDFContentIssue::Kind::PastedForm);
    }
    QVERIFY2(reopened.execute(Factory::createDelete({ reopened.node(reopenedCopy, Kind::Path) }), &errorText), qPrintable(errorText));
    QVERIFY(!reopened.node(reopenedCopy, Kind::Path).isValid());
    QCOMPARE(reopened.session()->getUndoStack()->getCount(), size_t(1));
}

void ContentGroupsTest::uniqueWritten()
{
    // The written document: the first use draws the new form, the second the old one, which is unchanged; the page is
    // the same bitmap as before the command (the copy paints what the form painted)
    const QByteArray content = "q 1 0 0 1 10 10 cm /Fm0 Do Q q 1 0 0 1 60 60 cm /Fm0 Do Q";
    const QByteArray formContent = "1 0 0 rg 0 0 10 10 re f";
    const PDFDocument document = formsDocument({ content }, [&formContent](PDFDocumentBuilder* builder)
    {
        return Documents::DictionaryEntries{ { "Fm0", addForm(builder, formContent) } };
    });
    ContentGroupsFixture fixture(document);
    const Key key = fixture.page();
    QVERIFY(key.isValid());
    const PDFObjectReference form = formOf(fixture, key, "Fm0");
    const PDFObject formBefore = fixture.session()->getObjectByReference(form);

    QString errorText;
    QVERIFY2(fixture.execute(PDFContentGroupCommands::createMakeFormUnique(fixture.node(key, Kind::FormUse, 0)), &errorText), qPrintable(errorText));
    PDFContentWriteResult result;
    const PDFDocumentPointer written = fixture.writePagePreview(&result);
    QVERIFY(written);

    // Read again: two forms, the names of the session, the old object as it was, the copy with the same content
    ContentGroupsFixture reopened(*written);
    const Key reopenedKey = reopened.page();
    QVERIFY(reopenedKey.isValid());
    QCOMPARE(reopened.written(reopenedKey), QByteArray("q 1 0 0 1 10 10 cm /Fm1 Do Q q 1 0 0 1 60 60 cm /Fm0 Do Q"));
    const PDFObjectReference copy = formOf(reopened, reopenedKey, "Fm1");
    const PDFObjectReference old = formOf(reopened, reopenedKey, "Fm0");
    QVERIFY(copy.isValid() && old.isValid() && copy != old);
    QVERIFY(reopened.get(reopened.node(reopenedKey, Kind::FormUse, 0))->getData().xobject == copy);
    QVERIFY(reopened.get(reopened.node(reopenedKey, Kind::FormUse, 1))->getData().xobject == old);
    QCOMPARE(written->getObjectByReference(old), formBefore);
    const PDFObject copyObject = written->getObjectByReference(copy);
    QVERIFY(copyObject.isStream());
    QCOMPARE(Documents::tokens(written->getDecodedStream(copyObject.getStream())), formContent);
    QCOMPARE(numbers(copyObject.getStream()->getDictionary()->get("BBox")), Reals({ 0, 0, 10, 10 }));

    // Two red squares of 10 x 10 points: 200 whole pixels of the image of 200 x 200 (the smoothing of an edge can
    // only add)
    const QImage expected = renderPage(document);
    QVERIFY2(paintedPixels(expected) >= 200, qPrintable(QString::number(paintedPixels(expected))));
    QVERIFY(expected == renderPage(*written));
}

void ContentGroupsTest::patternCellShared()
{
    // Contract 11: two paths use one pattern; a path of its cell is deleted - the cell is ONE object, so both paths
    // show the changed cell. The number of the uses is 2, exact, before and after.
    const QByteArray cellContent = "1 0 0 rg 0 0 5 5 re f 0 0 1 rg 5 5 5 5 re f";
    const PDFDocument document = Documents::createDocument("/Pattern cs /P0 scn 0 0 50 50 re f 60 60 50 50 re f", [&cellContent](PDFDocumentBuilder* builder)
    {
        const PDFObject pattern = Documents::addStreamObject(builder, { { "Type", PDFObject::createName("Pattern") }, { "PatternType", PDFObject::createInteger(1) },
                                                                        { "PaintType", PDFObject::createInteger(1) }, { "TilingType", PDFObject::createInteger(1) },
                                                                        { "BBox", Documents::createIntegerArrayObject({ 0, 0, 10, 10 }) },
                                                                        { "XStep", PDFObject::createInteger(10) }, { "YStep", PDFObject::createInteger(10) },
                                                                        { "Resources", Documents::createDictionaryObject({ }) } }, cellContent);
        PDFDictionaryBuilder resources;
        resources.addEntry(PDFInplaceOrMemoryString("Pattern"), Documents::createDictionaryObject({ { "P0", pattern } }));
        return resources;
    });

    ContentGroupsFixture fixture(document);
    const Key key = fixture.page();
    QVERIFY(key.isValid());
    const PDFObjectReference pattern = fixture.pattern(key, "P0");
    const Key cell = Key::createPatternCell(pattern);
    QVERIFY(fixture.loadContainer(cell));
    QCOMPARE(fixture.written(cell), cellContent);

    const auto uses = [&fixture, pattern]
    {
        const PDFContentSharedOwnersPointer owners = PDFContentSharedContent::collectOwners(fixture.session()->getDocument(), fixture.session()->getReplacedObjectsRevision(), nullptr);
        return PDFContentSharedContent::getUses(fixture.session(), owners.get(), pattern);
    };
    QCOMPARE(uses().count, PDFInteger(2));
    QVERIFY(uses().isExact);

    // The blue square of the cell is deleted
    QString errorText;
    QVERIFY2(fixture.execute(Factory::createDelete({ fixture.node(cell, Kind::Path, 1) }), &errorText), qPrintable(errorText));
    QVERIFY2(!fixture.written(cell).contains("5 5 5 5 re f") && fixture.written(cell).contains("0 0 5 5 re f"), fixture.written(cell).constData());
    QCOMPARE(uses().count, PDFInteger(2));
    QVERIFY(uses().isExact);

    // Both paths of the page still name the one pattern, and the written document has the one changed cell
    for (size_t i = 0; i < 2; ++i)
    {
        QCOMPARE(PDFContentPatterns::getPatternOfNode(fixture.session(), key, fixture.node(key, Kind::Path, i).node, false), PDFObject::createReference(pattern));
    }

    PDFContentWriteResult result;
    const PDFDocumentPointer written = fixture.writePagePreview(&result);
    QVERIFY(written);
    ContentGroupsFixture reopened(*written);
    const Key reopenedKey = reopened.page();
    const PDFObject first = PDFContentPatterns::getPatternOfNode(reopened.session(), reopenedKey, reopened.node(reopenedKey, Kind::Path, 0).node, false);
    const PDFObject second = PDFContentPatterns::getPatternOfNode(reopened.session(), reopenedKey, reopened.node(reopenedKey, Kind::Path, 1).node, false);
    QVERIFY(first.isReference());
    QCOMPARE(first, second);
    const PDFObject writtenCell = written->getObjectByReference(first.getReference());
    QVERIFY(writtenCell.isStream());
    const QByteArray writtenContent = Documents::tokens(written->getDecodedStream(writtenCell.getStream()));
    QVERIFY2(!writtenContent.contains("5 5 5 5 re f") && writtenContent.contains("1 0 0 rg 0 0 5 5 re f"), writtenContent.constData());

    // The bitmap: before the page has blue pixels in both paths (the image row y is 200 - the y of the page), after
    // none, and the red squares stay in both
    const auto count = [](const QImage& image, const QRect& area, bool isBlue)
    {
        int pixels = 0;
        for (int y = area.top(); y <= area.bottom(); ++y)
        {
            for (int x = area.left(); x <= area.right(); ++x)
            {
                const QRgb pixel = image.pixel(x, y);
                const bool isPixelBlue = qBlue(pixel) > 200 && qRed(pixel) < 60 && qGreen(pixel) < 60;
                const bool isPixelRed = qRed(pixel) > 200 && qBlue(pixel) < 60 && qGreen(pixel) < 60;
                pixels += (isBlue ? isPixelBlue : isPixelRed) ? 1 : 0;
            }
        }
        return pixels;
    };
    const QImage before = renderPage(document);
    const QImage after = renderPage(*written);
    for (const QRect& area : { QRect(0, 150, 50, 50), QRect(60, 90, 50, 50) })
    {
        QVERIFY(count(before, area, true) > 100);
        QVERIFY(count(before, area, false) > 100);
        QCOMPARE(count(after, area, true), 0);
        QVERIFY(count(after, area, false) > 100);
    }
}

void ContentGroupsTest::uniqueUndoRedoJson()
{
    const QByteArray content = "/Fm0 Do /Fm0 Do";
    const auto createForms = [](PDFDocumentBuilder* builder) { return Documents::DictionaryEntries{ { "Fm0", addForm(builder, "0 0 5 5 re f") } }; };
    ContentGroupsFixture fixture(formsDocument({ content }, createForms));
    const Key key = fixture.page();
    const PDFObjectReference form = formOf(fixture, key, "Fm0");
    const PDFContentNodeReference use = fixture.node(key, Kind::FormUse, 1);

    const PDFContentCommandPointer command = PDFContentGroupCommands::createMakeFormUnique(use);
    QCOMPARE(command->getType(), QByteArray("make_form_unique"));
    QCOMPARE(command->getText(), QStringLiteral("Make Use Unique"));

    QString errorText;
    QVERIFY2(fixture.execute(command, &errorText), qPrintable(errorText));
    const QByteArray applied = "/Fm0 Do /Fm1 Do";
    QCOMPARE(fixture.written(key), applied);
    const PDFObjectReference copy = fixture.get(use)->getData().xobject;

    // Undo gives the use of the document, redo the same copy again
    QVERIFY(fixture.session()->undo().has_value());
    QCOMPARE(fixture.written(key), content);
    QVERIFY(fixture.get(use)->getData().xobject == form);
    QVERIFY(fixture.session()->redo().has_value());
    QCOMPARE(fixture.written(key), applied);
    QVERIFY(fixture.get(use)->getData().xobject == copy);

    const QJsonObject json = command->toJson();
    QCOMPARE(json.value("type").toString(), QStringLiteral("make_form_unique"));
    QVERIFY(json.contains("id"));
    QCOMPARE(json.size(), 2);

    ContentGroupsFixture replay(formsDocument({ content }, createForms));
    const Key replayKey = replay.page();
    std::vector<QString> errors;
    const PDFContentCommandPointer read = Factory::fromJson(json, replay.session(), QStringLiteral("operations.items[0]"), &errors);
    QVERIFY2(read && errors.empty(), errors.empty() ? "no command" : qPrintable(errors.front()));
    QVERIFY2(replay.execute(read, &errorText), qPrintable(errorText));
    QCOMPARE(replay.written(replayKey), applied);
    QCOMPARE(read->toJson(), json);

    // A script without the use is refused by the reader
    errors.clear();
    QVERIFY(!Factory::fromJson(QJsonObject{ { "type", "make_form_unique" } }, replay.session(), QStringLiteral("operations.items[0]"), &errors));
    QVERIFY(!errors.empty());
}

void ContentGroupsTest::groupIsGroup()
{
    // ISO 32000-2, 11.6.6: a transparency group is a form XObject with /Group << /S /Transparency >>; /I and /K are
    // false by default
    ContentGroupsFixture fixture(formsDocument({ "/Fm0 Do /Fm1 Do /Fm2 Do /Im1 Do" }, [](PDFDocumentBuilder* builder)
    {
        return Documents::DictionaryEntries{ { "Fm0", addForm(builder, "0 0 5 5 re f", { { "Group", Documents::createDictionaryObject({ { "S", PDFObject::createName("Transparency") } }) } }) },
                                             { "Fm1", addForm(builder, "0 0 5 5 re f") },
                                             { "Fm2", addForm(builder, "0 0 5 5 re f", { { "Group", Documents::createDictionaryObject({ { "S", PDFObject::createName("Foo") } }) } }) },
                                             { "Im1", addImage(builder) } };
    }));
    const Key key = fixture.page();
    QVERIFY(key.isValid());

    QVERIFY(PDFContentTransparencyGroups::isGroup(fixture.session(), key, fixture.node(key, Kind::FormUse, 0).node));
    QVERIFY(!PDFContentTransparencyGroups::isGroup(fixture.session(), key, fixture.node(key, Kind::FormUse, 1).node));
    QVERIFY(!PDFContentTransparencyGroups::isGroup(fixture.session(), key, fixture.node(key, Kind::FormUse, 2).node));
    QVERIFY(!PDFContentTransparencyGroups::isGroup(fixture.session(), key, fixture.node(key, Kind::Image).node));

    const std::optional<PDFContentTransparencyGroup> group = PDFContentTransparencyGroups::getGroup(fixture.session(), key, fixture.node(key, Kind::FormUse, 0).node);
    QVERIFY(group.has_value());
    QVERIFY(!group->isIsolated && !group->isKnockout && !group->space.has_value());
    QVERIFY(!PDFContentTransparencyGroups::getGroup(fixture.session(), key, fixture.node(key, Kind::FormUse, 1).node).has_value());
}

void ContentGroupsTest::groupSetIsolated()
{
    // /Group << /S /Transparency >>, isolated true: /I true and /K false written explicitly; the data of the stream
    // and every other key of the form are as they were
    ContentGroupsFixture fixture(groupDocument({ { "Group", Documents::createDictionaryObject({ { "S", PDFObject::createName("Transparency") } }) } }));
    const Key key = fixture.page();
    QVERIFY(key.isValid());
    const PDFContentNodeReference use = fixture.node(key, Kind::FormUse);
    const PDFObjectReference form = fixture.get(use)->getData().xobject;
    const PDFObject before = fixture.session()->getObjectByReference(form);

    const PDFContentCommandPointer command = PDFContentGroupCommands::createSetTransparencyGroup(use, true, std::nullopt, std::nullopt);
    QCOMPARE(command->getText(), QStringLiteral("Change Transparency Group"));
    QString errorText;
    QVERIFY2(fixture.execute(command, &errorText), qPrintable(errorText));

    const PDFObject group = groupOf(fixture, use);
    QVERIFY(group.isDictionary());
    QCOMPARE(group.getDictionary()->getCount(), size_t(3));
    QCOMPARE(group.getDictionary()->get("S"), PDFObject::createName("Transparency"));
    QCOMPARE(group.getDictionary()->get("I"), PDFObject::createBool(true));
    QCOMPARE(group.getDictionary()->get("K"), PDFObject::createBool(false));

    const PDFObject after = fixture.session()->getObjectByReference(form);
    QCOMPARE(*after.getStream()->getContent(), *before.getStream()->getContent());
    PDFDictionaryBuilder oldKeys(*formDictionary(before));
    PDFDictionaryBuilder newKeys(*formDictionary(after));
    oldKeys.removeEntry("Group");
    newKeys.removeEntry("Group");
    QVERIFY(oldKeys == newKeys);

    const std::optional<PDFContentTransparencyGroup> read = PDFContentTransparencyGroups::getGroup(fixture.session(), key, use.node);
    QVERIFY(read && read->isIsolated && !read->isKnockout);

    // Undo gives the object of the document again
    QVERIFY(fixture.session()->undo().has_value());
    QCOMPARE(fixture.session()->getObjectByReference(form), before);
}

void ContentGroupsTest::groupSetSpace()
{
    // The blending space /CS (ISO 32000-2, 11.6.6): a device space by its name; kept only for an isolated group - a
    // command, which sets isolated false, removes it; "none" removes it too
    ContentGroupsFixture fixture(groupDocument({ { "Group", Documents::createDictionaryObject({ { "S", PDFObject::createName("Transparency") } }) } }));
    const Key key = fixture.page();
    QVERIFY(key.isValid());
    const PDFContentNodeReference use = fixture.node(key, Kind::FormUse);
    const PDFContentColorSpace cmyk = PDFContentColorSpace::createDevice(PDFContentColorFamily::DeviceCMYK);
    QVERIFY(cmyk.isBlendSpace());

    QString errorText;
    QVERIFY2(fixture.execute(PDFContentGroupCommands::createSetTransparencyGroup(use, true, std::nullopt, cmyk), &errorText), qPrintable(errorText));
    QCOMPARE(groupOf(fixture, use).getDictionary()->get("CS"), PDFObject::createName("DeviceCMYK"));
    QCOMPARE(groupOf(fixture, use).getDictionary()->get("I"), PDFObject::createBool(true));
    const std::optional<PDFContentTransparencyGroup> read = PDFContentTransparencyGroups::getGroup(fixture.session(), key, use.node);
    QVERIFY(read && read->space && read->space->isEqual(cmyk));

    // The script names the device space
    const PDFContentCommandPointer command = PDFContentGroupCommands::createSetTransparencyGroup(use, std::nullopt, true, PDFContentColorSpace::createDevice(PDFContentColorFamily::DeviceRGB));
    QVERIFY2(fixture.execute(command, &errorText), qPrintable(errorText));
    QCOMPARE(groupOf(fixture, use).getDictionary()->get("CS"), PDFObject::createName("DeviceRGB"));
    QCOMPARE(groupOf(fixture, use).getDictionary()->get("K"), PDFObject::createBool(true));
    const QJsonObject json = command->toJson();
    QCOMPARE(json.value("type").toString(), QStringLiteral("set_transparency_group"));
    QCOMPARE(json.value("space").toString(), QStringLiteral("DeviceRGB"));
    QCOMPARE(json.value("knockout").toBool(false), true);
    QVERIFY(!json.contains("isolated"));
    std::vector<QString> errors;
    const PDFContentCommandPointer replayed = Factory::fromJson(json, fixture.session(), QStringLiteral("operations.items[0]"), &errors);
    QVERIFY2(replayed && errors.empty(), errors.empty() ? "no command" : qPrintable(errors.front()));
    QCOMPARE(replayed->toJson(), json);

    // "none" removes /CS and keeps the group isolated
    QVERIFY2(fixture.execute(PDFContentGroupCommands::createSetTransparencyGroup(use, std::nullopt, std::nullopt, PDFContentColorSpace()), &errorText), qPrintable(errorText));
    QVERIFY(!groupOf(fixture, use).getDictionary()->hasKey("CS"));
    QCOMPARE(groupOf(fixture, use).getDictionary()->get("I"), PDFObject::createBool(true));

    // Isolated false removes /CS
    QVERIFY2(fixture.execute(PDFContentGroupCommands::createSetTransparencyGroup(use, std::nullopt, std::nullopt, cmyk), &errorText), qPrintable(errorText));
    QVERIFY(groupOf(fixture, use).getDictionary()->hasKey("CS"));
    QVERIFY2(fixture.execute(PDFContentGroupCommands::createSetTransparencyGroup(use, false, std::nullopt, std::nullopt), &errorText), qPrintable(errorText));
    QCOMPARE(groupOf(fixture, use).getDictionary()->get("I"), PDFObject::createBool(false));
    QVERIFY(!groupOf(fixture, use).getDictionary()->hasKey("CS"));
}

void ContentGroupsTest::groupSpaceRefusals()
{
    // Not a blending space (ISO 32000-2, 11.6.6): Lab and the special spaces; a space for a group, which is not
    // isolated - refused with the texts of contract 9, the model unchanged
    ContentGroupsFixture fixture(groupDocument({ { "Group", Documents::createDictionaryObject({ { "S", PDFObject::createName("Transparency") }, { "I", PDFObject::createBool(true) } }) } }));
    const Key key = fixture.page();
    QVERIFY(key.isValid());
    const PDFContentNodeReference use = fixture.node(key, Kind::FormUse);
    const PDFObject before = groupOf(fixture, use);
    QVERIFY(PDFContentColorSpace::createDevice(PDFContentColorFamily::DeviceRGB).isBlendSpace());

    QString errorText;
    for (const PDFContentColorFamily family : { PDFContentColorFamily::Lab, PDFContentColorFamily::Indexed, PDFContentColorFamily::Separation, PDFContentColorFamily::DeviceN, PDFContentColorFamily::Pattern })
    {
        PDFContentColorSpace space;
        space.family = family;
        space.object = PDFObject::createName("CS0");
        QVERIFY(!fixture.execute(PDFContentGroupCommands::createSetTransparencyGroup(use, std::nullopt, std::nullopt, space), &errorText));
        QCOMPARE(errorText, QStringLiteral("A transparency group cannot blend in this color space."));
    }

    QVERIFY(!fixture.execute(PDFContentGroupCommands::createSetTransparencyGroup(use, false, std::nullopt, PDFContentColorSpace::createDevice(PDFContentColorFamily::DeviceRGB)), &errorText));
    QCOMPARE(errorText, QStringLiteral("Only an isolated group has a blending space of its own."));

    // A form, which is no transparency group, has no rows to set
    ContentGroupsFixture plain(groupDocument({ }));
    const Key plainKey = plain.page();
    QVERIFY(!plain.execute(PDFContentGroupCommands::createSetTransparencyGroup(plain.node(plainKey, Kind::FormUse), true, std::nullopt, std::nullopt), &errorText));
    QCOMPARE(errorText, QStringLiteral("The object is not a transparency group."));

    QCOMPARE(groupOf(fixture, use), before);
    QCOMPARE(fixture.session()->getUndoStack()->getCount(), size_t(0));
    QCOMPARE(fixture.session()->getReplacedObjectCount(), size_t(0));
}

void ContentGroupsTest::groupIndirectDictionary()
{
    // /Group 9 0 R shared by two forms: the changed form gets a direct /Group, the shared object is not replaced and
    // the other form still names it
    PDFObject shared;
    ContentGroupsFixture fixture(formsDocument({ "/Fm0 Do /Fm1 Do" }, [&shared](PDFDocumentBuilder* builder)
    {
        shared = Documents::addObject(builder, Documents::createDictionaryObject({ { "S", PDFObject::createName("Transparency") } }));
        return Documents::DictionaryEntries{ { "Fm0", addForm(builder, "0 0 5 5 re f", { { "Group", shared } }) },
                                             { "Fm1", addForm(builder, "0 0 5 5 re f", { { "Group", shared } }) } };
    }));
    const Key key = fixture.page();
    QVERIFY(key.isValid());
    const PDFContentNodeReference use = fixture.node(key, Kind::FormUse, 0);
    const PDFContentNodeReference other = fixture.node(key, Kind::FormUse, 1);
    QVERIFY(PDFContentTransparencyGroups::isGroup(fixture.session(), key, use.node));

    QString errorText;
    QVERIFY2(fixture.execute(PDFContentGroupCommands::createSetTransparencyGroup(use, true, std::nullopt, std::nullopt), &errorText), qPrintable(errorText));
    const PDFDictionary* changed = formDictionary(fixture.session()->getObjectByReference(fixture.get(use)->getData().xobject));
    QVERIFY(changed && changed->get("Group").isDictionary());
    QCOMPARE(changed->get("Group").getDictionary()->get("I"), PDFObject::createBool(true));

    QVERIFY(fixture.session()->getReplacedObject(shared.getReference()).isNull());
    QCOMPARE(fixture.session()->getObjectByReference(shared.getReference()), Documents::createDictionaryObject({ { "S", PDFObject::createName("Transparency") } }));
    QCOMPARE(formDictionary(fixture.session()->getObjectByReference(fixture.get(other)->getData().xobject))->get("Group"), shared);
    const std::optional<PDFContentTransparencyGroup> otherGroup = PDFContentTransparencyGroups::getGroup(fixture.session(), key, other.node);
    QVERIFY(otherGroup && !otherGroup->isIsolated);
}

void ContentGroupsTest::groupKeepsKeys()
{
    // Every other key of the old group dictionary is kept
    ContentGroupsFixture fixture(groupDocument({ { "Group", Documents::createDictionaryObject({ { "S", PDFObject::createName("Transparency") },
                                                                                               { "I", PDFObject::createBool(true) },
                                                                                               { "Foo", PDFObject::createInteger(1) } }) } }));
    const Key key = fixture.page();
    QVERIFY(key.isValid());
    const PDFContentNodeReference use = fixture.node(key, Kind::FormUse);

    QString errorText;
    QVERIFY2(fixture.execute(PDFContentGroupCommands::createSetTransparencyGroup(use, std::nullopt, true, std::nullopt), &errorText), qPrintable(errorText));
    const PDFObject group = groupOf(fixture, use);
    QCOMPARE(group.getDictionary()->getCount(), size_t(4));
    QCOMPARE(group.getDictionary()->get("Foo"), PDFObject::createInteger(1));
    QCOMPARE(group.getDictionary()->get("I"), PDFObject::createBool(true));
    QCOMPARE(group.getDictionary()->get("K"), PDFObject::createBool(true));
}

void ContentGroupsTest::groupUnchanged()
{
    // Isolated false for a group without /I: the dictionary gets the explicit /I false /K false - a change; the same
    // command again changes nothing and is refused as unchanged
    ContentGroupsFixture fixture(groupDocument({ { "Group", Documents::createDictionaryObject({ { "S", PDFObject::createName("Transparency") } }) } }));
    const Key key = fixture.page();
    QVERIFY(key.isValid());
    const PDFContentNodeReference use = fixture.node(key, Kind::FormUse);

    QString errorText;
    QVERIFY2(fixture.execute(PDFContentGroupCommands::createSetTransparencyGroup(use, false, std::nullopt, std::nullopt), &errorText), qPrintable(errorText));
    QCOMPARE(groupOf(fixture, use).getDictionary()->get("I"), PDFObject::createBool(false));
    QCOMPARE(groupOf(fixture, use).getDictionary()->get("K"), PDFObject::createBool(false));
    QCOMPARE(fixture.session()->getUndoStack()->getCount(), size_t(1));

    const PDFContentCommandPointer again = PDFContentGroupCommands::createSetTransparencyGroup(use, false, std::nullopt, std::nullopt);
    QVERIFY(!fixture.execute(again, &errorText));
    QVERIFY(again->isRefusedAsUnchanged());
    QCOMPARE(fixture.session()->getUndoStack()->getCount(), size_t(1));
}

// -------------------------------------------------------------------------------------------------
//  Contract 10: the model of a shading
// -------------------------------------------------------------------------------------------------

void ContentGroupsTest::groupSpaceIccProfile()
{
    // ISO 32000-2, 11.3.4 and 11.6.6: "lightness-chromaticity ICCBased colour spaces" are no blending spaces. The
    // data color space of a profile is the signature at the bytes 16 - 19 of its header (ICC.1, 7.2.6): 'Lab ' and
    // 'HSV ' are refused, 'RGB ' is taken by reference.
    std::vector<PDFObject> spaces;
    ContentGroupsFixture fixture(formsDocument({ "/Fm0 Do" }, [&spaces](PDFDocumentBuilder* builder)
    {
        for (const char* signature : { "Lab ", "HSV ", "RGB " })
        {
            QByteArray header(132, '\0');
            header.replace(16, 4, signature);
            const PDFObject profile = Documents::addStreamObject(builder, { { "N", PDFObject::createInteger(3) } }, header);
            spaces.push_back(Documents::addObject(builder, Documents::createArrayObject({ PDFObject::createName("ICCBased"), profile })));
        }
        const PDFObject group = Documents::createDictionaryObject({ { "S", PDFObject::createName("Transparency") }, { "I", PDFObject::createBool(true) } });
        return Documents::DictionaryEntries{ { "Fm0", addForm(builder, "0 0 5 5 re f", { { "Group", group } }) } };
    }));
    const Key key = fixture.page();
    QVERIFY(key.isValid());
    const PDFContentNodeReference use = fixture.node(key, Kind::FormUse);

    QString errorText;
    for (size_t i = 0; i < spaces.size(); ++i)
    {
        const std::optional<PDFContentColorSpace> space = PDFContentColorSpaces::resolve(fixture.session(), spaces[i], &errorText);
        QVERIFY2(space && space->family == PDFContentColorFamily::ICCBased, qPrintable(errorText));
        QCOMPARE(space->isBlendSpace(), i == 2);

        const bool isAccepted = fixture.execute(PDFContentGroupCommands::createSetTransparencyGroup(use, std::nullopt, std::nullopt, space), &errorText);
        if (i < 2)
        {
            QVERIFY(!isAccepted);
            QCOMPARE(errorText, QStringLiteral("A transparency group cannot blend in this color space."));
            QVERIFY(!groupOf(fixture, use).getDictionary()->hasKey("CS"));
        }
        else
        {
            QVERIFY2(isAccepted, qPrintable(errorText));
            QCOMPARE(groupOf(fixture, use).getDictionary()->get("CS"), spaces[i]);
        }
    }
}

void ContentGroupsTest::groupLuminosityMask()
{
    // ISO 32000-2, 11.6.6, the entry CS: "this entry shall be present ... for any transparency group XObject that has
    // no parent group or page from which to inherit - in particular, one that is the value of the G entry in a
    // soft-mask dictionary of subtype Luminosity". /Fm0 is drawn by the page AND is the /G of a luminosity mask: its
    // /CS is never taken away. /Fm1 is the /G of an alpha mask: nothing is required of it.
    ContentGroupsFixture fixture(Documents::createDocument("/Fm0 Do /Fm1 Do", [](PDFDocumentBuilder* builder)
    {
        const auto group = [] { return Documents::createDictionaryObject({ { "S", PDFObject::createName("Transparency") }, { "I", PDFObject::createBool(true) }, { "CS", PDFObject::createName("DeviceRGB") } }); };
        const PDFObject luminosity = addForm(builder, "0 0 5 5 re f", { { "Group", group() } });
        const PDFObject alpha = addForm(builder, "0 0 5 5 re f", { { "Group", group() } });
        const auto state = [](const char* subtype, const PDFObject& form)
        {
            return Documents::createDictionaryObject({ { "SMask", Documents::createDictionaryObject({ { "S", PDFObject::createName(subtype) }, { "G", form } }) } });
        };

        PDFDictionaryBuilder resources;
        resources.addEntry(PDFInplaceOrMemoryString("XObject"), Documents::createDictionaryObject({ { "Fm0", luminosity }, { "Fm1", alpha } }));
        resources.addEntry(PDFInplaceOrMemoryString("ExtGState"), Documents::createDictionaryObject({ { "GS0", state("Luminosity", luminosity) }, { "GS1", state("Alpha", alpha) } }));
        return resources;
    }));
    const Key key = fixture.page();
    QVERIFY(key.isValid());
    const PDFContentNodeReference masked = fixture.node(key, Kind::FormUse, 0);
    const PDFContentNodeReference other = fixture.node(key, Kind::FormUse, 1);
    const QString refusal = QStringLiteral("The form is also the group of a luminosity soft mask, which needs a blending space of its own: the space cannot be removed. Give this use its own copy of the form first.");

    // Isolated false and the space "none" would both take /CS away: refused, the group unchanged
    QString errorText;
    const PDFObject before = groupOf(fixture, masked);
    QVERIFY(!fixture.execute(PDFContentGroupCommands::createSetTransparencyGroup(masked, false, std::nullopt, std::nullopt), &errorText));
    QCOMPARE(errorText, refusal);
    QVERIFY(!fixture.execute(PDFContentGroupCommands::createSetTransparencyGroup(masked, std::nullopt, std::nullopt, PDFContentColorSpace()), &errorText));
    QCOMPARE(errorText, refusal);
    QCOMPARE(groupOf(fixture, masked), before);

    // A change, which keeps a space, is taken: the knockout flag, another space
    QVERIFY2(fixture.execute(PDFContentGroupCommands::createSetTransparencyGroup(masked, std::nullopt, true, std::nullopt), &errorText), qPrintable(errorText));
    QCOMPARE(groupOf(fixture, masked).getDictionary()->get("CS"), PDFObject::createName("DeviceRGB"));
    QVERIFY2(fixture.execute(PDFContentGroupCommands::createSetTransparencyGroup(masked, std::nullopt, std::nullopt, PDFContentColorSpace::createDevice(PDFContentColorFamily::DeviceCMYK)), &errorText), qPrintable(errorText));
    QCOMPARE(groupOf(fixture, masked).getDictionary()->get("CS"), PDFObject::createName("DeviceCMYK"));

    // The group of an alpha mask needs no space (11.6.5.1: only its alpha is used)
    QVERIFY2(fixture.execute(PDFContentGroupCommands::createSetTransparencyGroup(other, false, std::nullopt, std::nullopt), &errorText), qPrintable(errorText));
    QVERIFY(!groupOf(fixture, other).getDictionary()->hasKey("CS"));

    // The way out the text names: the use gets its own copy, which is the group of no mask
    QVERIFY2(fixture.execute(PDFContentGroupCommands::createMakeFormUnique(masked), &errorText), qPrintable(errorText));
    QVERIFY2(fixture.execute(PDFContentGroupCommands::createSetTransparencyGroup(masked, false, std::nullopt, std::nullopt), &errorText), qPrintable(errorText));
    QVERIFY(!groupOf(fixture, masked).getDictionary()->hasKey("CS"));
    QCOMPARE(groupOf(fixture, masked).getDictionary()->get("I"), PDFObject::createBool(false));
}

void ContentGroupsTest::makeGroupWritten()
{
    // Contract 9: the two paths become the content of a new form; the state run between them belongs to the run and
    // stays behind the use, the one in front stays in front. The fill color at the place of the use is red, so the
    // wrap of the use resets it to the default "0 g" (ISO 32000-2, 8.4.1: the initial color is black in DeviceGray);
    // each child sets its color inside of its own wrap. The name of the use is /Fm1: the allocator of stage E0 gives
    // the smallest positive number.
    ContentGroupsFixture fixture(plainDocument("1 0 0 rg 0 0 10 10 re f 0 0 1 rg 5 5 10 10 re f"));
    const Key key = fixture.page();
    QVERIFY(key.isValid());
    const PDFInteger objectNumberBefore = fixture.session()->getNextNewObjectNumber();

    QString errorText;
    QVERIFY2(fixture.execute(PDFContentGroupCommands::createMakeTransparencyGroup(nodesOf(fixture, key, Kind::Path, 2)), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), QByteArray("1 0 0 rg q 0 g /Fm1 Do Q 0 0 1 rg"));

    const PDFContentNodeReference use = fixture.node(key, Kind::FormUse);
    QVERIFY(use.isValid());
    QVERIFY(PDFContentTransparencyGroups::isGroup(fixture.session(), key, use.node));
    QCOMPARE(fixture.session()->getNextNewObjectNumber(), objectNumberBefore + 1);
    QCOMPARE(fixture.resources(key).getObject(Category::XObject, "Fm1"), PDFObject::createReference(fixture.get(use)->getData().xobject));

    const PDFObject form = formOfUse(fixture, use);
    const PDFDictionary* dictionary = formDictionary(form);
    QVERIFY(dictionary);
    QCOMPARE(dictionary->get("Type"), PDFObject::createName("XObject"));
    QCOMPARE(dictionary->get("Subtype"), PDFObject::createName("Form"));
    QCOMPARE(numbers(dictionary->get("BBox")), Reals({ 0, 0, 15, 15 }));
    QCOMPARE(dictionary->get("Group"), Documents::createDictionaryObject({ { "S", PDFObject::createName("Transparency") }, { "I", PDFObject::createBool(false) }, { "K", PDFObject::createBool(false) } }));
    QVERIFY(!dictionary->hasKey("Matrix"));
    QVERIFY(dictionary->get("Resources").isDictionary());
    QCOMPARE(dictionary->get("Length"), PDFObject::createInteger(form.getStream()->getContent()->size()));
    QCOMPARE(contentOf(form), QByteArray("q 1 0 0 rg 0 0 10 10 re f Q q 0 0 1 rg 5 5 10 10 re f Q"));

    // The box of the use in the page is the box of the form
    QCOMPARE(fixture.session()->getContainer(key)->getDrawnBoundingBox(use.node), QRectF(0, 0, 15, 15));
}

void ContentGroupsTest::makeGroupDefaultPlace()
{
    // The state of the place is the default: the wrap of the use has no operator but Do, the children no color
    ContentGroupsFixture fixture(plainDocument("0 0 10 10 re f 5 5 10 10 re f"));
    const Key key = fixture.page();

    QString errorText;
    QVERIFY2(fixture.execute(PDFContentGroupCommands::createMakeTransparencyGroup(nodesOf(fixture, key, Kind::Path, 2)), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), QByteArray("q /Fm1 Do Q"));

    const QByteArray content = contentOf(formOfUse(fixture, fixture.node(key, Kind::FormUse)));
    QVERIFY2(!hasColorOperator(content), content.constData());
    QVERIFY2(content.contains("0 0 10 10 re f") && content.contains("5 5 10 10 re f"), content.constData());
    QVERIFY2(content.indexOf("0 0 10 10 re f") < content.indexOf("5 5 10 10 re f"), content.constData());
}

void ContentGroupsTest::makeGroupUnderMatrix()
{
    // The path is (10, 20) - (20, 30) in the space of the page. The form space is the default space of the page: the
    // use is drawn under the inverse of the matrix of its place (the inverse of [2 0 0 2 10 20] is [0.5 0 0 0.5 -5
    // -10]), the path keeps its matrix inside of the form.
    ContentGroupsFixture fixture(plainDocument("2 0 0 2 10 20 cm 0 0 5 5 re f"));
    const Key key = fixture.page();

    QString errorText;
    QVERIFY2(fixture.execute(PDFContentGroupCommands::createMakeTransparencyGroup(nodesOf(fixture, key, Kind::Path, 1)), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), QByteArray("2 0 0 2 10 20 cm q 0.5 0 0 0.5 -5 -10 cm /Fm1 Do Q"));

    const PDFContentNodeReference use = fixture.node(key, Kind::FormUse);
    const PDFObject form = formOfUse(fixture, use);
    QVERIFY(formDictionary(form));
    QCOMPARE(numbers(formDictionary(form)->get("BBox")), Reals({ 10, 20, 20, 30 }));
    QVERIFY2(contentOf(form).contains("2 0 0 2 10 20 cm 0 0 5 5 re f"), contentOf(form).constData());
    QCOMPARE(fixture.session()->getContainer(key)->getDrawnBoundingBox(use.node), QRectF(10, 20, 10, 10));
}

void ContentGroupsTest::makeGroupStrokeMargin()
{
    // Contract 9, /BBox: a stroke of the width 2 with the miter join and the default miter limit 10 reaches 2 x 10 /
    // 2 = 10 beyond its path; with a round join 2 x 1.4142 / 2 = 1.4142, rounded outward to 2 decimals
    const std::vector<std::pair<QByteArray, Reals>> cases = { { "2 w 0 0 10 10 re S", { -10, -10, 20, 20 } },
                                                              { "2 w 1 j 0 0 10 10 re S", { -1.42, -1.42, 11.42, 11.42 } } };
    for (const auto& item : cases)
    {
        ContentGroupsFixture fixture(plainDocument(item.first));
        const Key key = fixture.page();

        QString errorText;
        QVERIFY2(fixture.execute(PDFContentGroupCommands::createMakeTransparencyGroup(nodesOf(fixture, key, Kind::Path, 1)), &errorText), qPrintable(errorText));
        const PDFObject form = formOfUse(fixture, fixture.node(key, Kind::FormUse));
        QVERIFY(formDictionary(form));
        QCOMPARE(numbers(formDictionary(form)->get("BBox")), item.second);
    }
}

void ContentGroupsTest::makeGroupBox()
{
    // The box of a new group (contract 9, /BBox), by hand:
    //  - a matrix scales the margin: the width 2 under the scale 3, the miter limit 10: 2 x 3 x 10 / 2 = 30 around
    //    the path (0, 0) - (30, 30);
    //  - a miter limit below the square root of 2 counts as the square root of 2 (a bevel reaches that far);
    //  - the largest scale of a matrix, which is no uniform scale: [3 0 0 1] has 3; a rotation by 90 degrees with the
    //    scale 2 has 2 and maps (0, 0) - (10, 10) to (-20, 0) - (0, 20);
    //  - a filled path has no margin; a box lower than 1 unit is grown to 1 unit around its center (0.2);
    //  - two nodes: the union of the boxes grown by the LARGEST margin (10 of the stroked one);
    //  - no node: a null rectangle
    QCOMPARE(groupBoxOf("3 0 0 3 0 0 cm 2 w 0 0 10 10 re S"), QRectF(QPointF(-30, -30), QPointF(60, 60)));
    QCOMPARE(groupBoxOf("2 w 1 M 0 0 10 10 re S"), QRectF(QPointF(-1.42, -1.42), QPointF(11.42, 11.42)));
    QCOMPARE(groupBoxOf("3 0 0 1 0 0 cm 2 w 1 j 0 0 10 10 re S"), QRectF(QPointF(-4.25, -4.25), QPointF(34.25, 14.25)));
    QCOMPARE(groupBoxOf("0 2 -2 0 0 0 cm 1 w 1 j 0 0 10 10 re S"), QRectF(QPointF(-21.42, -1.42), QPointF(1.42, 21.42)));
    QCOMPARE(groupBoxOf("0 0 10 0.4 re f"), QRectF(QPointF(0, -0.3), QPointF(10, 0.7)));
    QCOMPARE(groupBoxOf("0 0 10 10 re f 2 w 20 0 10 10 re S", 2), QRectF(QPointF(-10, -10), QPointF(40, 20)));
    QVERIFY(groupBoxOf("0 0 10 10 re f", 0).isNull());

    // A text: one em of its font around its box - the size 12 under the text matrix of the scale 2 is 24
    ContentGroupsFixture fixture(Documents::createDocument("BT /F1 12 Tf 2 0 0 2 20 30 Tm (AB) Tj ET", [](PDFDocumentBuilder* builder)
    {
        PDFDictionaryBuilder resources;
        resources.addEntry(PDFInplaceOrMemoryString("Font"), Documents::createDictionaryObject({ { "F1", Documents::addSimpleFontObject(builder) } }));
        return resources;
    }));
    const Key key = fixture.page();
    const PDFContentNodeReference text = fixture.node(key, Kind::TextObject);
    QVERIFY(text.isValid());
    const QRectF drawn = fixture.session()->getContainer(key)->getDrawnBoundingBox(text.node);
    QVERIFY(drawn.width() > 1.0 && drawn.height() > 1.0);
    const QRectF box = PDFContentTransparencyGroups::getGroupBox(fixture.session(), key, { text.node });
    QCOMPARE(box.left(), std::floor((drawn.left() - 24.0) * 100.0 + 1e-6) / 100.0);
    QCOMPARE(box.top(), std::floor((drawn.top() - 24.0) * 100.0 + 1e-6) / 100.0);
    QCOMPARE(box.right(), std::ceil((drawn.right() + 24.0) * 100.0 - 1e-6) / 100.0);
    QCOMPARE(box.bottom(), std::ceil((drawn.bottom() + 24.0) * 100.0 - 1e-6) / 100.0);
}

void ContentGroupsTest::makeGroupStateAtPlace()
{
    // The state at Do is applied to the group as a whole: the use resets what its place sets - the gray 0.5 to the
    // default "0 g", the opacity 0.5 to 1 by an ExtGState - and the child sets both inside of the form
    ContentGroupsFixture fixture(Documents::createDocument("0.5 g /GS0 gs 0 0 10 10 re f", [](PDFDocumentBuilder*)
    {
        PDFDictionaryBuilder resources;
        resources.addEntry(PDFInplaceOrMemoryString("ExtGState"), Documents::createDictionaryObject({ { "GS0", Documents::createDictionaryObject({ { "ca", PDFObject::createReal(0.5) } }) } }));
        return resources;
    }));
    const Key key = fixture.page();

    QString errorText;
    QVERIFY2(fixture.execute(PDFContentGroupCommands::createMakeTransparencyGroup(nodesOf(fixture, key, Kind::Path, 1)), &errorText), qPrintable(errorText));

    // "0.5 g /GS0 gs q <0 g and /name gs in the order of the writer> /Fm1 Do Q"
    const QByteArray written = fixture.written(key);
    const QByteArrayList tokens = written.split(' ');
    QVERIFY2(written.startsWith("0.5 g /GS0 gs q ") && written.endsWith(" /Fm1 Do Q") && tokens.size() == 12, written.constData());
    const QByteArray wrap = tokens.mid(5, 4).join(' ');
    QByteArray stateName;
    if (wrap.startsWith("0 g /") && wrap.endsWith(" gs"))
    {
        stateName = tokens[7].mid(1);
    }
    else if (wrap.startsWith("/") && wrap.endsWith(" gs 0 g"))
    {
        stateName = tokens[5].mid(1);
    }
    QVERIFY2(!stateName.isEmpty(), written.constData());
    const PDFObject wrapState = fixture.session()->getObject(fixture.resources(key).getObject(Category::ExtGState, stateName));
    QVERIFY(wrapState.isDictionary());
    QCOMPARE(numbers(Documents::createArrayObject({ wrapState.getDictionary()->get("ca") })), Reals({ 1 }));

    // The child inside of the form: "q 0.5 g /name gs 0 0 10 10 re f Q" (the two in the order of the writer) with
    // << /ca 0.5 >> in the resources of the form
    const PDFObject form = formOfUse(fixture, fixture.node(key, Kind::FormUse));
    const QByteArray content = contentOf(form);
    QVERIFY2(content.startsWith("q ") && content.endsWith(" 0 0 10 10 re f Q") && content.contains("0.5 g") && content.split(' ').size() == 12, content.constData());
    const PDFObject states = fixture.session()->getObject(formDictionary(form)->get("Resources").getDictionary()->get("ExtGState"));
    QVERIFY(states.isDictionary());
    QCOMPARE(states.getDictionary()->getCount(), size_t(1));
    QVERIFY2(content.contains('/' + states.getDictionary()->getKey(0).getString() + " gs"), content.constData());
    const PDFObject childState = fixture.session()->getObject(states.getDictionary()->getValue(0));
    QVERIFY(childState.isDictionary());
    QCOMPARE(numbers(Documents::createArrayObject({ childState.getDictionary()->get("ca") })), Reals({ 0.5 }));
}

void ContentGroupsTest::makeGroupSameLook()
{
    // What the command bakes and moves - the state of every object, the matrices, the pattern under its matrix and
    // the soft mask - gives the same bitmap of the page before and after. The painter of this row (PDFRenderer on a
    // QPainter) composites NO isolated and no knockout group, so this row cannot fail on /I or /K of the new group:
    // that is the row makeGroupComposited (and the dictionary in makeGroupWritten). The objects: a red square; a blue
    // one over it with the blend mode Multiply and the opacity 0.6; a square filled with a tiling pattern under a
    // matrix; a green square under a luminosity soft mask.
    const QByteArray content = "1 0 0 rg 20 20 80 80 re f q /GS0 gs 0 0 1 rg 60 60 80 80 re f Q "
                               "q 2 0 0 2 0 0 cm /Pattern cs /P0 scn 60 10 30 30 re f Q q /GS1 gs 0 1 0 rg 20 120 60 60 re f Q";
    const PDFDocument document = Documents::createDocument(content, [](PDFDocumentBuilder* builder)
    {
        const PDFObject maskGroup = Documents::createDictionaryObject({ { "S", PDFObject::createName("Transparency") }, { "CS", PDFObject::createName("DeviceGray") } });
        const PDFObject mask = Documents::addStreamObject(builder, { { "Type", PDFObject::createName("XObject") }, { "Subtype", PDFObject::createName("Form") },
                                                                     { "BBox", Documents::createIntegerArrayObject({ 0, 0, 200, 200 }) }, { "Group", maskGroup },
                                                                     { "Resources", Documents::createDictionaryObject({ }) } }, "0.5 g 0 0 200 200 re f");
        const PDFObject blend = Documents::createDictionaryObject({ { "BM", PDFObject::createName("Multiply") }, { "ca", PDFObject::createReal(0.6) } });
        const PDFObject masked = Documents::createDictionaryObject({ { "SMask", Documents::createDictionaryObject({ { "S", PDFObject::createName("Luminosity") }, { "G", mask } }) } });

        PDFDictionaryBuilder resources;
        resources.addEntry(PDFInplaceOrMemoryString("ExtGState"), Documents::createDictionaryObject({ { "GS0", blend }, { "GS1", masked } }));
        resources.addEntry(PDFInplaceOrMemoryString("Pattern"), Documents::createDictionaryObject({ { "P0", addPattern(builder, Pattern::Colored) } }));
        return resources;
    });

    ContentGroupsFixture fixture(document);
    const Key key = fixture.page();
    QVERIFY(key.isValid());
    std::vector<PDFContentNodeReference> nodes = nodesOf(fixture, key, Kind::Group, 3);
    nodes.push_back(fixture.node(key, Kind::Path, 0));

    QString errorText;
    QVERIFY2(fixture.execute(PDFContentGroupCommands::createMakeTransparencyGroup(nodes), &errorText), qPrintable(errorText));
    QVERIFY2(fixture.written(key).endsWith("/Fm1 Do Q"), fixture.written(key).constData());

    PDFContentWriteResult result;
    const PDFDocumentPointer written = fixture.writePagePreview(&result);
    QVERIFY(written);

    const QImage expected = renderPage(document);
    const QImage actual = renderPage(*written);
    QVERIFY2(paintedPixels(expected) > 1000, qPrintable(QString::number(paintedPixels(expected))));
    QVERIFY(expected == actual);
}

void ContentGroupsTest::makeGroupNotAdjacent()
{
    // The group stands at ONE place of the order: an object between the objects of the run would get in front of or
    // behind all of them - refused. A state run between them is no object: it stays behind the use.
    const QString refusal = QStringLiteral("The objects of a transparency group must follow each other in the content: another object stands between them. Select it too, or change the order first.");

    ContentGroupsFixture apart(plainDocument("0 0 5 5 re f 10 0 5 5 re f 20 0 5 5 re f"));
    const Key apartKey = apart.page();
    const QByteArray before = apart.written(apartKey);
    QString errorText;
    QVERIFY(!apart.execute(PDFContentGroupCommands::createMakeTransparencyGroup({ apart.node(apartKey, Kind::Path, 0), apart.node(apartKey, Kind::Path, 2) }), &errorText));
    QCOMPARE(errorText, refusal);
    QCOMPARE(apart.written(apartKey), before);
    QCOMPARE(apart.session()->getUndoStack()->getCount(), size_t(0));

    ContentGroupsFixture fixture(plainDocument("0 0 5 5 re f 1 0 0 rg 10 0 5 5 re f 20 0 5 5 re f"));
    const Key key = fixture.page();
    QVERIFY2(fixture.execute(PDFContentGroupCommands::createMakeTransparencyGroup(nodesOf(fixture, key, Kind::Path, 2)), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), QByteArray("q /Fm1 Do Q 1 0 0 rg 20 0 5 5 re f"));
    const QByteArray content = contentOf(formOfUse(fixture, fixture.node(key, Kind::FormUse)));
    QVERIFY2(content.contains("1 0 0 rg 10 0 5 5 re f") && content.contains("0 0 5 5 re f"), content.constData());
}

void ContentGroupsTest::makeGroupTagged()
{
    // A sequence of the structure never moves into another content stream (the form would need /StructParents and an
    // array of the parent tree, ISO 32000-2, 14.7.5.4): refused. Objects INSIDE of one sequence: the use stands inside
    // of it and belongs to it as a whole - nothing of the structure changes.
    ContentGroupsFixture fixture(plainDocument("/P << /MCID 0 >> BDC 0 0 5 5 re f 10 0 5 5 re f EMC"));
    const Key key = fixture.page();
    const PDFContentNodeReference sequence = fixture.node(key, Kind::MarkedContent);
    QVERIFY(sequence.isValid() && fixture.get(sequence)->getData().mcid.has_value());
    const PDFContentStructureModelPointer structure = fixture.session()->getStructure();
    const QByteArray before = fixture.written(key);

    QString errorText;
    QVERIFY(!fixture.execute(PDFContentGroupCommands::createMakeTransparencyGroup({ sequence }), &errorText));
    QCOMPARE(errorText, QStringLiteral("Tagged content cannot be moved into a transparency group: the form would need structure entries of its own. Select the objects inside of one tag, or remove the tag first."));
    QCOMPARE(fixture.written(key), before);

    QVERIFY2(fixture.execute(PDFContentGroupCommands::createMakeTransparencyGroup(nodesOf(fixture, key, Kind::Path, 2)), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), QByteArray("/P << /MCID 0 >> BDC q /Fm1 Do Q EMC"));
    QVERIFY(fixture.session()->getStructure() == structure);
    const PDFObject form = formOfUse(fixture, fixture.node(key, Kind::FormUse));
    QVERIFY(formDictionary(form) && !formDictionary(form)->hasKey("StructParents") && !formDictionary(form)->hasKey("StructParent"));
    QVERIFY2(!contentOf(form).contains("MCID") && !contentOf(form).contains("BDC"), contentOf(form).constData());
}

void ContentGroupsTest::makeGroupLayer()
{
    // A layer wrapper, which is selected, moves into the form with its nodes: the content of the form has the
    // wrapper and the /Properties of the form name the SAME group object
    PDFObject layer;
    ContentGroupsFixture fixture(Documents::createDocument("/OC /MC0 BDC 0 0 5 5 re f EMC 10 0 5 5 re f", [&layer](PDFDocumentBuilder* builder)
    {
        layer = Documents::addObject(builder, Documents::createDictionaryObject({ { "Type", PDFObject::createName("OCG") }, { "Name", PDFObject::createString("L") } }));
        PDFDictionaryBuilder resources;
        resources.addEntry(PDFInplaceOrMemoryString("Properties"), Documents::createDictionaryObject({ { "MC0", layer } }));
        return resources;
    }));
    const Key key = fixture.page();
    const PDFContentNodeReference wrapper = fixture.node(key, Kind::MarkedContent);
    QVERIFY(wrapper.isValid() && layer.isReference());
    const PDFInteger objectNumberBefore = fixture.session()->getNextNewObjectNumber();

    QString errorText;
    QVERIFY2(fixture.execute(PDFContentGroupCommands::createMakeTransparencyGroup({ wrapper, fixture.node(key, Kind::Path, 1) }), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), QByteArray("q /Fm1 Do Q"));
    QCOMPARE(fixture.session()->getNextNewObjectNumber(), objectNumberBefore + 1);

    const PDFObject form = formOfUse(fixture, fixture.node(key, Kind::FormUse));
    QVERIFY(formDictionary(form));
    const PDFObject properties = formDictionary(form)->get("Resources").getDictionary()->get("Properties");
    QVERIFY(properties.isDictionary());
    QCOMPARE(properties.getDictionary()->getCount(), size_t(1));
    QCOMPARE(properties.getDictionary()->getValue(0), layer);
    const QByteArray name = properties.getDictionary()->getKey(0).getString();
    const QByteArray content = contentOf(form);
    QVERIFY2(content.contains("/OC /" + name + " BDC 0 0 5 5 re f EMC") && content.contains("10 0 5 5 re f"), content.constData());
}

void ContentGroupsTest::makeGroupClipRefusals()
{
    // The two texts of the Group command of stage E0, word by word: the content of a form ends a clipping path set
    // inside as q ... Q does
    const QString clipSet = QStringLiteral("An object to group sets a clipping path for the objects behind it: in a group it would not clip them any more. Group it together with them.");
    const QString clipBetween = QStringLiteral("A clipping path lies between the objects to group: the objects behind it would lose it. Group it together with them, or group objects on one side of it.");

    // The clipping path and the first of the two paths it clips
    ContentGroupsFixture first(plainDocument("0 0 50 50 re W n 0 0 10 10 re f 20 0 5 5 re f"));
    const Key firstKey = first.page();
    const QByteArray before = first.written(firstKey);
    QString errorText;
    QVERIFY(!first.execute(PDFContentGroupCommands::createMakeTransparencyGroup(nodesOf(first, firstKey, Kind::Path, 2)), &errorText));
    QCOMPARE(errorText, clipSet);
    QCOMPARE(first.written(firstKey), before);

    // With everything behind it: taken, the clip is inside of the form
    QVERIFY2(first.execute(PDFContentGroupCommands::createMakeTransparencyGroup(nodesOf(first, firstKey, Kind::Path, 3)), &errorText), qPrintable(errorText));
    QCOMPARE(first.written(firstKey), QByteArray("q /Fm1 Do Q"));
    const QByteArray content = contentOf(formOfUse(first, first.node(firstKey, Kind::FormUse)));
    QVERIFY2(content.contains("0 0 50 50 re W n") && content.contains("0 0 10 10 re f") && content.contains("20 0 5 5 re f"), content.constData());

    // A clipping path between the two paths
    ContentGroupsFixture second(plainDocument("0 0 10 10 re f 0 0 50 50 re W n 20 0 5 5 re f"));
    const Key secondKey = second.page();
    QVERIFY(!second.execute(PDFContentGroupCommands::createMakeTransparencyGroup({ second.node(secondKey, Kind::Path, 0), second.node(secondKey, Kind::Path, 2) }), &errorText));
    QCOMPARE(errorText, clipBetween);
}

void ContentGroupsTest::makeGroupRefusals()
{
    // No object; an object named twice; objects of two parents; an object, which paints nothing. The model, the undo
    // stack and the new objects of the session are unchanged.
    ContentGroupsFixture fixture(plainDocument("0 0 5 5 re f q 10 0 5 5 re f Q 0 0 m 0 0 l f"));
    const Key key = fixture.page();
    const PDFContentNodeReference outer = fixture.node(key, Kind::Path, 0);
    const PDFContentNodeReference inner = fixture.node(key, Kind::Path, 1);
    const PDFContentNodeReference empty = fixture.node(key, Kind::Path, 2);
    QVERIFY(outer.isValid() && inner.isValid() && empty.isValid());
    const QByteArray before = fixture.written(key);
    const PDFInteger objectNumberBefore = fixture.session()->getNextNewObjectNumber();

    QString errorText;
    QVERIFY(!fixture.execute(PDFContentGroupCommands::createMakeTransparencyGroup({ }), &errorText));
    QCOMPARE(errorText, QStringLiteral("There is no object to group."));
    QVERIFY(!fixture.execute(PDFContentGroupCommands::createMakeTransparencyGroup({ outer, outer }), &errorText));
    QCOMPARE(errorText, QStringLiteral("The change names an object twice."));
    QVERIFY(!fixture.execute(PDFContentGroupCommands::createMakeTransparencyGroup({ outer, inner }), &errorText));
    QCOMPARE(errorText, QStringLiteral("Only objects of one parent can be grouped."));
    QVERIFY(!fixture.execute(PDFContentGroupCommands::createMakeTransparencyGroup({ empty }), &errorText));
    QCOMPARE(errorText, QStringLiteral("The objects paint nothing: a transparency group of them would be empty."));

    QCOMPARE(fixture.written(key), before);
    QCOMPARE(fixture.session()->getUndoStack()->getCount(), size_t(0));
    QCOMPARE(fixture.session()->getNextNewObjectNumber(), objectNumberBefore);
}

void ContentGroupsTest::makeGroupByReference()
{
    // The resources of the form name every object BY REFERENCE: the pattern and the image of the page are the same
    // objects, and the only new object of the session is the form. The pattern space of a pattern used in a form is
    // the form space times the pattern matrix (ISO 32000-2, 8.7.3.1) and the form space is the default space of the
    // page: no copy of the pattern (rule R-5) is made, also for a path under a matrix.
    for (const QByteArray& content : { QByteArray("q 2 0 0 2 10 10 cm /Pattern cs /P0 scn 0 0 20 20 re f Q q 10 0 0 10 100 100 cm /Im1 Do Q"),
                                       QByteArray("2 0 0 2 10 10 cm /Pattern cs /P0 scn 0 0 20 20 re f /Im1 Do") })
    {
        ContentGroupsFixture fixture(patternDocument(content, { Pattern::Colored }));
        const Key key = fixture.page();
        const PDFObjectReference pattern = fixture.pattern(key, "P0");
        const PDFObject image = fixture.resource(key, Category::XObject, "Im1");
        QVERIFY(pattern.isValid() && image.isReference());
        const PDFInteger objectNumberBefore = fixture.session()->getNextNewObjectNumber();

        std::vector<PDFContentNodeReference> nodes = nodesOf(fixture, key, Kind::Group, 2);
        if (!nodes.front().isValid())
        {
            nodes = { fixture.node(key, Kind::Path), fixture.node(key, Kind::Image) };
        }

        QString errorText;
        QVERIFY2(fixture.execute(PDFContentGroupCommands::createMakeTransparencyGroup(nodes), &errorText), qPrintable(errorText));
        QCOMPARE(fixture.session()->getNextNewObjectNumber(), objectNumberBefore + 1);

        const PDFObject form = formOfUse(fixture, fixture.node(key, Kind::FormUse));
        QVERIFY(formDictionary(form));
        const PDFDictionary* resources = formDictionary(form)->get("Resources").getDictionary();
        const PDFObject patterns = resources->get("Pattern");
        const PDFObject images = resources->get("XObject");
        QVERIFY(patterns.isDictionary() && images.isDictionary());
        QCOMPARE(patterns.getDictionary()->getCount(), size_t(1));
        QCOMPARE(patterns.getDictionary()->getValue(0), PDFObject::createReference(pattern));
        QCOMPARE(images.getDictionary()->getCount(), size_t(1));
        QCOMPARE(images.getDictionary()->getValue(0), image);
    }
}

void ContentGroupsTest::makeGroupReadOnlyAfter()
{
    // Contract 8: a form created in the session is read-only until the changes are applied; the rows of the group
    // work for it at once (replaceObject accepts a new object)
    ContentGroupsFixture fixture(plainDocument("0 0 10 10 re f"));
    const Key key = fixture.page();

    QString errorText;
    QVERIFY2(fixture.execute(PDFContentGroupCommands::createMakeTransparencyGroup(nodesOf(fixture, key, Kind::Path, 1)), &errorText), qPrintable(errorText));
    const PDFContentNodeReference use = fixture.node(key, Kind::FormUse);
    const Key form = Key::createForm(fixture.get(use)->getData().xobject);
    QVERIFY(fixture.session()->getContainer(form) || fixture.loadContainer(form));

    const PDFContentContainerPointer container = fixture.session()->getContainer(form);
    QVERIFY(container && container->isReadOnly());
    const PDFContentNodeReference path = fixture.node(form, Kind::Path);
    QVERIFY(path.isValid());
    QVERIFY(!fixture.execute(Factory::createDelete({ path }), &errorText));

    QVERIFY2(fixture.execute(PDFContentGroupCommands::createSetTransparencyGroup(use, true, true, std::nullopt), &errorText), qPrintable(errorText));
    QCOMPARE(groupOf(fixture, use), Documents::createDictionaryObject({ { "S", PDFObject::createName("Transparency") }, { "I", PDFObject::createBool(true) }, { "K", PDFObject::createBool(true) } }));
    const std::optional<PDFContentTransparencyGroup> group = PDFContentTransparencyGroups::getGroup(fixture.session(), key, use.node);
    QVERIFY(group && group->isIsolated && group->isKnockout && !group->space);
}

void ContentGroupsTest::makeGroupUndoRedoJson()
{
    const QByteArray content = "0 0 10 10 re f 5 5 10 10 re f";
    ContentGroupsFixture fixture(plainDocument(content));
    const Key key = fixture.page();

    const PDFContentCommandPointer command = PDFContentGroupCommands::createMakeTransparencyGroup(nodesOf(fixture, key, Kind::Path, 2));
    QVERIFY(command);
    QCOMPARE(command->getType(), QByteArray("make_transparency_group"));
    QCOMPARE(command->getText(), QStringLiteral("Make Transparency Group"));

    QString errorText;
    QVERIFY2(fixture.execute(command, &errorText), qPrintable(errorText));
    const QByteArray applied = "q /Fm1 Do Q";
    QCOMPARE(fixture.written(key), applied);
    const PDFObjectReference form = fixture.get(fixture.node(key, Kind::FormUse))->getData().xobject;

    // Undo gives the content of the document (no use, the two paths), redo the same form again
    QVERIFY(fixture.session()->undo().has_value());
    QCOMPARE(fixture.written(key), content);
    QVERIFY(!fixture.node(key, Kind::FormUse).isValid());
    QVERIFY(fixture.session()->redo().has_value());
    QCOMPARE(fixture.written(key), applied);
    QVERIFY(fixture.get(fixture.node(key, Kind::FormUse))->getData().xobject == form);

    const QJsonObject json = command->toJson();
    QCOMPARE(json.value("type").toString(), QStringLiteral("make_transparency_group"));
    QCOMPARE(json.value("ids").toArray().size(), 2);
    QCOMPARE(json.size(), 2);

    ContentGroupsFixture replay(plainDocument(content));
    const Key replayKey = replay.page();
    std::vector<QString> errors;
    const PDFContentCommandPointer read = Factory::fromJson(json, replay.session(), QStringLiteral("operations.items[0]"), &errors);
    QVERIFY2(read && errors.empty(), errors.empty() ? "no command" : qPrintable(errors.front()));
    QVERIFY2(replay.execute(read, &errorText), qPrintable(errorText));
    QCOMPARE(replay.written(replayKey), applied);
    QCOMPARE(read->toJson(), json);

    // A script without objects and a script with an unknown key are refused by the reader
    for (const QJsonObject& wrong : { QJsonObject{ { "type", "make_transparency_group" } },
                                      QJsonObject{ { "type", "make_transparency_group" }, { "ids", json.value("ids") }, { "isolated", true } } })
    {
        errors.clear();
        QVERIFY(!Factory::fromJson(wrong, replay.session(), QStringLiteral("operations.items[0]"), &errors));
        QVERIFY(!errors.empty());
    }
}

void ContentGroupsTest::makeGroupInFormInherited()
{
    // ISO 32000-2, 8.10.1: a form begins with the graphics state of its Do. The form sets no color, so its two
    // squares are red in its first use and blue in its second one. A transparency group of them inherits the color
    // the same way - through the Do of the group, which stands where the color is still the inherited one: nothing is
    // set in the wrap of the use and nothing inside of the new form. (The value of the FIRST use baked into the group
    // would paint the second use red.)
    const QByteArray pageContent = "1 0 0 rg /Fm0 Do q 1 0 0 1 50 0 cm 0 0 1 rg /Fm0 Do Q";
    const PDFDocument document = formUsesDocument(pageContent, "0 0 10 10 re f 5 5 10 10 re f");
    ContentGroupsFixture fixture(document);
    const Key page = fixture.page();
    const Key form = Key::createForm(formOf(fixture, page, "Fm0"));
    QVERIFY(fixture.loadContainer(form));

    QString errorText;
    QVERIFY2(fixture.execute(PDFContentGroupCommands::createMakeTransparencyGroup(nodesOf(fixture, form, Kind::Path, 2)), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(form), QByteArray("q /Fm1 Do Q"));
    QCOMPARE(contentOf(formOfUse(fixture, fixture.node(form, Kind::FormUse))), QByteArray("0 0 10 10 re f 5 5 10 10 re f"));

    // The picture of both uses is what it was: the square of the first use is red, of the second one blue (the page
    // is 200 x 200 units, a pixel a unit, the y axis downwards: the point (7, 7) is the pixel (7, 192))
    PDFContentWriteResult result;
    const PDFDocumentPointer written = fixture.writePagePreview(&result);
    QVERIFY(written);
    const QImage expected = renderPage(document);
    const QImage actual = renderPage(*written);
    QCOMPARE(QColor(expected.pixel(7, 192)), QColor(255, 0, 0));
    QCOMPARE(QColor(expected.pixel(57, 192)), QColor(0, 0, 255));
    QCOMPARE(QColor(actual.pixel(7, 192)), QColor(255, 0, 0));
    QCOMPARE(QColor(actual.pixel(57, 192)), QColor(0, 0, 255));
    QVERIFY(expected == actual);

    // The first square inherits its color, the second one sets it: only the second one is baked, and the state run
    // of the run stays behind the use
    ContentGroupsFixture mixed(formUsesDocument(pageContent, "0 0 10 10 re f 0.5 g 5 5 10 10 re f"));
    const Key mixedForm = Key::createForm(formOf(mixed, mixed.page(), "Fm0"));
    QVERIFY(mixed.loadContainer(mixedForm));
    QVERIFY2(mixed.execute(PDFContentGroupCommands::createMakeTransparencyGroup(nodesOf(mixed, mixedForm, Kind::Path, 2)), &errorText), qPrintable(errorText));
    QCOMPARE(mixed.written(mixedForm), QByteArray("q /Fm1 Do Q 0.5 g"));
    QCOMPARE(contentOf(formOfUse(mixed, mixed.node(mixedForm, Kind::FormUse))), QByteArray("0 0 10 10 re f q 0.5 g 5 5 10 10 re f Q"));
}

void ContentGroupsTest::makeGroupInFormWithoutResources()
{
    // R23-1: a form WITHOUT /Resources (ISO 32000-2, Table 93: optional) takes the names of its content from the
    // resources of the page (7.8.3; NOTES.txt 7.8.3: of the content drawing it first, then of the page). The group form
    // made inside of it has /Resources of its own (contract 9), which are the only ones its content is read with
    // (7.8.3) - so they must name the font /F1 and the image /Im0 of the page, by reference. The WRITTEN page is the
    // same picture: the text and the image of the group are drawn.
    //  A form WITH /Resources of its own, which define /F1 but not /Im0, uses them alone (7.8.3): /Im0 is drawn
    // neither before nor after (its use is a part, which cannot be read, and is not moved), the group of the text takes
    // /F1 of the form and nothing of the page.
    for (const bool hasPartialResources : { false, true })
    {
        PDFDocumentBuilder builder;
        const PDFObject font = Documents::addStandardFontObject(&builder, "Helvetica");
        const PDFObject image = addImage(&builder);
        Documents::DictionaryEntries formEntries = { { "Type", PDFObject::createName("XObject") }, { "Subtype", PDFObject::createName("Form") },
                                                     { "BBox", Documents::createIntegerArrayObject({ 0, 0, 10, 10 }) } };
        if (hasPartialResources)
        {
            formEntries.emplace_back("Resources", Documents::createDictionaryObject({ { "Font", Documents::createDictionaryObject({ { "F1", font } }) } }));
        }
        const PDFObject form = Documents::addStreamObject(&builder, std::move(formEntries), "BT /F1 4 Tf 1 6 Td (A) Tj ET q 4 0 0 4 5 1 cm /Im0 Do Q");
        const PDFObjectReference pageReference = builder.appendPage(QRectF(0, 0, Documents::PAGE_SIZE, Documents::PAGE_SIZE));
        builder.mergeTo(pageReference, Documents::createDictionaryObject({ { "Contents", Documents::addStreamObject(&builder, Documents::DictionaryEntries(), "q 10 0 0 10 20 20 cm /Fm0 Do Q") },
                                                                           { "Resources", Documents::createDictionaryObject({ { "XObject", Documents::createDictionaryObject({ { "Fm0", form }, { "Im0", image } }) },
                                                                                                                             { "Font", Documents::createDictionaryObject({ { "F1", font } }) } }) } }));
        const PDFDocument document = builder.build();

        ContentGroupsFixture fixture(document);
        QVERIFY(fixture.page().isValid());
        const Key key = Key::createForm(form.getReference());
        QVERIFY(fixture.loadContainer(key));
        QString errorText;
        std::vector<PDFContentNodeReference> nodes = { fixture.node(key, Kind::TextObject) };
        if (!hasPartialResources)
        {
            nodes.push_back(fixture.node(key, Kind::Group));
        }
        QVERIFY2(fixture.execute(PDFContentGroupCommands::createMakeTransparencyGroup(nodes), &errorText), qPrintable(errorText));

        // The resources of the group form: the font, and the image only where the form had it
        const PDFObject group = formOfUse(fixture, fixture.node(key, Kind::FormUse));
        QVERIFY(formDictionary(group));
        const PDFObject resources = fixture.session()->getObject(formDictionary(group)->get("Resources"));
        QVERIFY(resources.isDictionary());
        const PDFObject fonts = fixture.session()->getObject(resources.getDictionary()->get("Font"));
        QVERIFY(fonts.isDictionary());
        QCOMPARE(fonts.getDictionary()->get("F1"), font);
        const PDFObject xobjects = fixture.session()->getObject(resources.getDictionary()->get("XObject"));
        if (hasPartialResources)
        {
            QVERIFY(!xobjects.isDictionary() || xobjects.getDictionary()->get("Im0").isNull());
        }
        else
        {
            QVERIFY(xobjects.isDictionary());
            QCOMPARE(xobjects.getDictionary()->get("Im0"), image);
        }

        // The written page: the same picture; the glyph (form point (1, 6) and above: the pixels from (30, 120) up)
        // and the image (the form square (5, 1) - (9, 5): the pixels (70 - 110, 130 - 170)) are painted where the form
        // has them
        PDFContentWriteResult result;
        const PDFDocumentPointer written = fixture.writePagePreview(&result);
        QVERIFY(written);
        const QImage expected = renderPage(document);
        const QImage actual = renderPage(*written);
        QCOMPARE(QColor(expected.pixel(90, 150)), hasPartialResources ? QColor(Qt::white) : QColor(0x40, 0x40, 0x40));
        QVERIFY(paintedPixels(expected.copy(20, 60, 50, 60)) > 0);
        QVERIFY2(differentPixels(expected, actual, 1) == 0, qPrintable(QStringLiteral("%1 pixels differ").arg(differentPixels(expected, actual, 1))));
    }

    //  A moved use of a form Fm2 WITHOUT /Resources inside of a form with /Resources << /Font /F1 /XObject /Fm2 >>:
    // Fm2 took /F1 from the form drawing it (NOTES.txt 7.8.3); now the group form draws it, so the group gets every
    // entry of the form, /F1 too, and the glyph of Fm2 is still drawn.
    PDFDocumentBuilder builder;
    const PDFObject font = Documents::addStandardFontObject(&builder, "Helvetica");
    const PDFObject inner = Documents::addStreamObject(&builder, { { "Type", PDFObject::createName("XObject") }, { "Subtype", PDFObject::createName("Form") },
                                                                   { "BBox", Documents::createIntegerArrayObject({ 0, 0, 10, 10 }) } }, "BT /F1 4 Tf 0 1 Td (B) Tj ET");
    const PDFObject outer = addForm(&builder, "0 0 1 1 re f q 1 0 0 1 4 4 cm /Fm2 Do Q",
                                    { { "Resources", Documents::createDictionaryObject({ { "Font", Documents::createDictionaryObject({ { "F1", font } }) },
                                                                                         { "XObject", Documents::createDictionaryObject({ { "Fm2", inner } }) } }) } });
    const PDFObjectReference pageReference = builder.appendPage(QRectF(0, 0, Documents::PAGE_SIZE, Documents::PAGE_SIZE));
    builder.mergeTo(pageReference, Documents::createDictionaryObject({ { "Contents", Documents::addStreamObject(&builder, Documents::DictionaryEntries(), "q 10 0 0 10 20 20 cm /Fm0 Do Q") },
                                                                       { "Resources", Documents::createDictionaryObject({ { "XObject", Documents::createDictionaryObject({ { "Fm0", outer } }) } }) } }));
    const PDFDocument nested = builder.build();
    ContentGroupsFixture fixture(nested);
    QVERIFY(fixture.page().isValid());
    const Key key = Key::createForm(outer.getReference());
    QVERIFY(fixture.loadContainer(key));
    QString errorText;
    QVERIFY2(fixture.execute(PDFContentGroupCommands::createMakeTransparencyGroup({ fixture.node(key, Kind::Group) }), &errorText), qPrintable(errorText));
    const PDFObject group = formOfUse(fixture, fixture.node(key, Kind::FormUse, 0));
    QVERIFY(formDictionary(group));
    const PDFObject resources = fixture.session()->getObject(formDictionary(group)->get("Resources"));
    QVERIFY(resources.isDictionary());
    const PDFObject fonts = fixture.session()->getObject(resources.getDictionary()->get("Font"));
    QVERIFY(fonts.isDictionary());
    QCOMPARE(fonts.getDictionary()->get("F1"), font);

    PDFContentWriteResult result;
    const PDFDocumentPointer written = fixture.writePagePreview(&result);
    QVERIFY(written);
    const QImage expected = renderPage(nested);
    QVERIFY(paintedPixels(expected.copy(60, 60, 40, 60)) > 0);
    QVERIFY2(differentPixels(expected, renderPage(*written), 1) == 0, "the glyph of the nested form is lost");
}

void ContentGroupsTest::makeGroupInFormSharedContexts()
{
    // R25-3: a form WITHOUT /Resources drawn by two pages takes /Im0 from each of them (ISO 32000-2, 7.8.3; NOTES.txt
    // 7.8.3) - a dark gray image on page 1, a light gray one on page 2. A group made of the image keeps /Im0 BY VALUE
    // in its own /Resources (7.8.3: the only resources of its content), and the content of the form is then
    // "q /Fm1 Do Q", which names no /Im0 - so page 2 would show the image of page 1 (an image leaves no state behind,
    // so no name of it is kept by the writer's check either; a text would leave its font). The command is refused
    // with its reason, the session unchanged. When both pages give /Im0 the same image object, the group is made.
    for (const bool isSameImage : { false, true })
    {
        PDFDocumentBuilder builder;
        const PDFObject dark = addImage(&builder);
        const PDFObject light = isSameImage ? dark : Documents::addStreamObject(&builder, { { "Type", PDFObject::createName("XObject") }, { "Subtype", PDFObject::createName("Image") },
                                                                                            { "Width", PDFObject::createInteger(1) }, { "Height", PDFObject::createInteger(1) },
                                                                                            { "ColorSpace", PDFObject::createName("DeviceGray") },
                                                                                            { "BitsPerComponent", PDFObject::createInteger(8) } }, QByteArray(1, '\xC0'));
        const PDFObject form = Documents::addStreamObject(&builder, { { "Type", PDFObject::createName("XObject") }, { "Subtype", PDFObject::createName("Form") },
                                                                      { "BBox", Documents::createIntegerArrayObject({ 0, 0, 10, 10 }) } }, "q 4 0 0 4 5 1 cm /Im0 Do Q");
        for (const PDFObject& image : { dark, light })
        {
            const PDFObjectReference pageReference = builder.appendPage(QRectF(0, 0, Documents::PAGE_SIZE, Documents::PAGE_SIZE));
            builder.mergeTo(pageReference, Documents::createDictionaryObject({ { "Contents", Documents::addStreamObject(&builder, Documents::DictionaryEntries(), "q 10 0 0 10 20 20 cm /Fm0 Do Q") },
                                                                               { "Resources", Documents::createDictionaryObject({ { "XObject", Documents::createDictionaryObject({ { "Fm0", form }, { "Im0", image } }) } }) } }));
        }
        const PDFDocument document = builder.build();

        ContentGroupsFixture fixture(document);
        QVERIFY(fixture.page().isValid());
        const Key key = Key::createForm(form.getReference());
        QVERIFY(fixture.loadContainer(key));
        const PDFContentContainerPointer before = fixture.session()->getContainer(key);
        QString errorText;
        const bool isExecuted = fixture.execute(PDFContentGroupCommands::createMakeTransparencyGroup({ fixture.node(key, Kind::Group) }), &errorText);
        if (isSameImage)
        {
            QVERIFY2(isExecuted, qPrintable(errorText));
            const PDFObject group = formOfUse(fixture, fixture.node(key, Kind::FormUse));
            QVERIFY(formDictionary(group));
            const PDFObject resources = fixture.session()->getObject(formDictionary(group)->get("Resources"));
            QVERIFY(resources.isDictionary());
            const PDFObject xobjects = fixture.session()->getObject(resources.getDictionary()->get("XObject"));
            QVERIFY(xobjects.isDictionary());
            QCOMPARE(xobjects.getDictionary()->get("Im0"), dark);
            continue;
        }

        if (isExecuted)
        {
            // The defect: the group took the image of page 1; the whole document is written, so page 2 shows it
            const PDFContentEditSnapshotPointer snapshot = fixture.session()->createSnapshot();
            PDFDocumentBuilder writtenBuilder(&document);
            const PDFContentWriteResult result = PDFContentDocumentWriter::write(&document, *snapshot, &writtenBuilder, PDFContentDocumentWriter::Options(), nullptr, nullptr);
            QStringList texts;
            for (const auto& item : result.errors)
            {
                for (const PDFContentWriteError& error : item.second)
                {
                    texts.append(error.text);
                }
            }
            QFAIL(qPrintable(result.status == PDFContentWriteResult::Status::Success ? QStringLiteral("the document is written: page 2 shows the image of page 1 (changed silently)")
                                                                                       : QStringLiteral("refused only by the writer: ") + texts.join(QStringLiteral(" | "))));
        }
        QCOMPARE(errorText, QStringLiteral("The form has no resources of its own and the places, which draw it, give its objects different resources: a transparency group of them would change the look of another place."));
        QVERIFY(fixture.session()->getContainer(key) == before);
        QVERIFY(fixture.getNodeIds(key, Kind::FormUse).empty());
    }
}

void ContentGroupsTest::rendererGroupIsolation()
{
    // Fix wave E4, decision 1: PDFTransparencyRenderer composites a group by ITS OWN /I (ISO 32000-2, 11.4.5), not by
    // the flag of its parent. The page: a green backdrop over its lower half, two forms on it, each a transparency
    // group with a blue square of the blend mode Multiply (opacity 1) - Fm0 isolated (/I true), Fm1 not (/I false) -,
    // and a red square of the blend mode Screen directly on the page over the white paper. By the formulas of 11.3.6
    // (C_r = (1 - a_s / a_r) C_b + a_s / a_r ((1 - a_b) C_s + a_b B(C_b, C_s))):
    //  - Fm0: its elements are composited onto a fully transparent initial backdrop (11.4.5, a_b = 0): C = C_s = blue;
    //    the group (blue, alpha 1) over green by Normal: blue (0, 0, 1).
    //  - Fm1: the backdrop of the group is the green of the page (a_b = 1): C = B(green, blue) = Multiply = (0 x 0,
    //    1 x 0, 0 x 1) = black (0, 0, 0).
    //  - The red Screen square: the page group is an isolated group (11.4.7), so the square is composited onto its
    //    transparent initial backdrop (C = red) and the page group is then composited with the white paper: red
    //    (1, 0, 0) - Screen with the paper itself would give white (1 - (1 - 1)(1 - 0) = 1).
    PDFDocumentBuilder builder;
    const PDFObject multiply = Documents::createDictionaryObject({ { "BM", PDFObject::createName("Multiply") } });
    const PDFObject screen = Documents::createDictionaryObject({ { "BM", PDFObject::createName("Screen") } });
    Documents::DictionaryEntries forms;
    for (const bool isIsolated : { true, false })
    {
        const PDFObject group = Documents::createDictionaryObject({ { "S", PDFObject::createName("Transparency") }, { "I", PDFObject::createBool(isIsolated) } });
        forms.emplace_back(isIsolated ? "Fm0" : "Fm1", addForm(&builder, "/GS0 gs 0 0 1 rg 2 2 6 6 re f",
                                                               { { "Group", group }, { "Resources", Documents::createDictionaryObject({ { "ExtGState", Documents::createDictionaryObject({ { "GS0", multiply } }) } }) } }));
    }
    const PDFObjectReference pageReference = builder.appendPage(QRectF(0, 0, Documents::PAGE_SIZE, Documents::PAGE_SIZE));
    builder.mergeTo(pageReference, Documents::createDictionaryObject({ { "Contents", Documents::addStreamObject(&builder, Documents::DictionaryEntries(),
                                                                                                             "0 1 0 rg 0 0 200 100 re f q 10 0 0 10 20 20 cm /Fm0 Do Q q 10 0 0 10 120 20 cm /Fm1 Do Q "
                                                                                                             "/GS1 gs 1 0 0 rg 100 150 20 20 re f") },
                                                                       { "Resources", Documents::createDictionaryObject({ { "XObject", Documents::createDictionaryObject(forms) },
                                                                                                                         { "ExtGState", Documents::createDictionaryObject({ { "GS1", screen } }) } }) } }));
    const PDFDocument document = builder.build();
    const QImage image = renderPageComposited(document);

    // The square of Fm0 is the page area (40 - 100, 40 - 100): the pixel (80, 120) is its point (80, 80); the square of
    // Fm1 (140 - 200, 40 - 100): the pixel (180, 120); the red square (100 - 120, 150 - 170): the pixel (110, 40); the
    // green backdrop alone: the pixel (10, 190)
    auto isColor = [](const QColor& color, int red, int green, int blue) { return qAbs(color.red() - red) <= 2 && qAbs(color.green() - green) <= 2 && qAbs(color.blue() - blue) <= 2; };
    const QColor isolated(image.pixel(80, 120));
    const QColor nonIsolated(image.pixel(180, 120));
    const QColor pageScreen(image.pixel(110, 40));
    const QColor backdrop(image.pixel(10, 190));
    QVERIFY2(isColor(backdrop, 0, 255, 0), qPrintable(backdrop.name()));
    QVERIFY2(isColor(isolated, 0, 0, 255), qPrintable(isolated.name()));
    QVERIFY2(isColor(nonIsolated, 0, 0, 0), qPrintable(nonIsolated.name()));
    QVERIFY2(isColor(pageScreen, 255, 0, 0), qPrintable(pageScreen.name()));
}

void ContentGroupsTest::makeGroupInFormExplicit()
{
    // A color the form sets itself is known: it is set inside of the group for each square - also "0 g", which equals
    // the default of a page (the group begins with the color of the place of the use of the form, not with a
    // default). The wrap of the use resets no color: every square sets its own.
    ContentGroupsFixture fixture(formUsesDocument("1 0 0 rg /Fm0 Do", "0 g 0 0 10 10 re f 0.5 g 5 5 10 10 re f"));
    const Key form = Key::createForm(formOf(fixture, fixture.page(), "Fm0"));
    QVERIFY(fixture.loadContainer(form));

    QString errorText;
    QVERIFY2(fixture.execute(PDFContentGroupCommands::createMakeTransparencyGroup(nodesOf(fixture, form, Kind::Path, 2)), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(form), QByteArray("0 g q /Fm1 Do Q 0.5 g"));
    QCOMPARE(contentOf(formOfUse(fixture, fixture.node(form, Kind::FormUse))), QByteArray("q 0 g 0 0 10 10 re f Q q 0.5 g 5 5 10 10 re f Q"));

    // A matrix the form sets itself (no q) is in effect at the place: the form space of the group is the default
    // space of the container, so the use is drawn with the inverse - [2 0 0 2 1 1]^-1 = [0.5 0 0 0.5 -0.5 -0.5] -
    // and the square stands under its matrix inside of the group
    ContentGroupsFixture scaled(formUsesDocument("/Fm0 Do", "2 0 0 2 1 1 cm 0 0 3 3 re f"));
    const Key scaledForm = Key::createForm(formOf(scaled, scaled.page(), "Fm0"));
    QVERIFY(scaled.loadContainer(scaledForm));
    QVERIFY2(scaled.execute(PDFContentGroupCommands::createMakeTransparencyGroup(nodesOf(scaled, scaledForm, Kind::Path, 1)), &errorText), qPrintable(errorText));
    QCOMPARE(scaled.written(scaledForm), QByteArray("2 0 0 2 1 1 cm q 0.5 0 0 0.5 -0.5 -0.5 cm /Fm1 Do Q"));
    QCOMPARE(contentOf(formOfUse(scaled, scaled.node(scaledForm, Kind::FormUse))), QByteArray("q 2 0 0 2 1 1 cm 0 0 3 3 re f Q"));
    QCOMPARE(numbers(formDictionary(formOfUse(scaled, scaled.node(scaledForm, Kind::FormUse)))->get("BBox")), Reals({ 1, 1, 7, 7 }));
}

void ContentGroupsTest::makeGroupInFormTransparency()
{
    // The alpha, the blend mode and the soft mask at Do are applied to the group as a whole (ISO 32000-2, 11.6.6).
    //  (a) The form sets the opacity 0.5 itself in front of the square: the wrap of the use resets it to 1 and the
    //      square sets 0.5 inside of the group - as on a page.
    const PDFObject half = Documents::createDictionaryObject({ { "ca", PDFObject::createReal(0.5) } });
    ContentGroupsFixture fixture(formUsesDocument("/Fm0 Do", "/GS0 gs 0 0 10 10 re f",
                                                  { { "Resources", Documents::createDictionaryObject({ { "ExtGState", Documents::createDictionaryObject({ { "GS0", half } }) } }) } }));
    const Key form = Key::createForm(formOf(fixture, fixture.page(), "Fm0"));
    QVERIFY(fixture.loadContainer(form));

    QString errorText;
    QVERIFY2(fixture.execute(PDFContentGroupCommands::createMakeTransparencyGroup(nodesOf(fixture, form, Kind::Path, 1)), &errorText), qPrintable(errorText));
    const QByteArrayList tokens = fixture.written(form).split(' ');
    QCOMPARE(tokens.size(), 8);
    QCOMPARE(tokens.mid(0, 3).join(' '), QByteArray("/GS0 gs q"));
    QCOMPARE(tokens.mid(4).join(' '), QByteArray("gs /Fm1 Do Q"));
    const PDFObject wrapState = fixture.session()->getObject(fixture.resources(form).getObject(Category::ExtGState, tokens[3].mid(1)));
    QVERIFY(wrapState.isDictionary());
    QByteArrayList wrapKeys = keys(wrapState);
    wrapKeys.removeAll("Type");
    QCOMPARE(wrapKeys, QByteArrayList({ "ca" }));
    QCOMPARE(numbers(Documents::createArrayObject({ wrapState.getDictionary()->get("ca") })), Reals({ 1 }));

    const PDFObject group = formOfUse(fixture, fixture.node(form, Kind::FormUse));
    const QByteArrayList childTokens = contentOf(group).split(' ');
    QCOMPARE(childTokens.size(), 10);
    QCOMPARE(childTokens.mid(2).join(' '), QByteArray("gs 0 0 10 10 re f Q"));
    const PDFObject states = formDictionary(group)->get("Resources").getDictionary()->get("ExtGState");
    QVERIFY(states.isDictionary());
    const PDFObject childState = fixture.session()->getObject(states.getDictionary()->get(childTokens[1].mid(1)));
    QVERIFY(childState.isDictionary());
    QCOMPARE(numbers(Documents::createArrayObject({ childState.getDictionary()->get("ca") })), Reals({ 0.5 }));

    //  (b) The form is drawn under the opacity 0.5 of its place and sets none: its two squares are painted with 0.5
    //      one by one, a group of them would be painted with 0.5 as a whole - another picture where they overlap,
    //      which no operator of the group can undo (the value of the use is not known inside of the form). Refused.
    PDFDocumentBuilder builder;
    const PDFObject squares = addForm(&builder, "0 0 10 10 re f 5 5 10 10 re f");
    const PDFObjectReference pageReference = builder.appendPage(QRectF(0, 0, Documents::PAGE_SIZE, Documents::PAGE_SIZE));
    builder.mergeTo(pageReference, Documents::createDictionaryObject({ { "Contents", Documents::addStreamObject(&builder, Documents::DictionaryEntries(), "/GS0 gs /Fm0 Do") },
                                                                       { "Resources", Documents::createDictionaryObject({ { "XObject", Documents::createDictionaryObject({ { "Fm0", squares } }) },
                                                                                                                         { "ExtGState", Documents::createDictionaryObject({ { "GS0", half } }) } }) } }));
    ContentGroupsFixture inherited(builder.build());
    const Key inheritedForm = Key::createForm(formOf(inherited, inherited.page(), "Fm0"));
    QVERIFY(inherited.loadContainer(inheritedForm));
    QVERIFY(!inherited.execute(PDFContentGroupCommands::createMakeTransparencyGroup(nodesOf(inherited, inheritedForm, Kind::Path, 2)), &errorText));
    QCOMPARE(errorText, QStringLiteral("The objects take their transparency from the place, where their form is used: a transparency group of them would not look the same."));
    QCOMPARE(inherited.written(inheritedForm), QByteArray("0 0 10 10 re f 5 5 10 10 re f"));
    QCOMPARE(inherited.session()->getUndoStack()->getCount(), size_t(0));
}

void ContentGroupsTest::makeGroupKnockoutParent()
{
    // ISO 32000-2, 11.4.4, NOTE 5: a group paints what its objects painted one by one only when it is not isolated
    // AND "has the same knockout attribute as its parent group". The parent group of the new group is the group of
    // its container: /K of the /Group of the form (or of the page); a container, which is no transparency group
    // (a plain form, a page without /Group), has none of its own - /K false.
    const PDFObject knockout = Documents::createDictionaryObject({ { "S", PDFObject::createName("Transparency") }, { "K", PDFObject::createBool(true) } });
    const PDFObject plain = Documents::createDictionaryObject({ { "S", PDFObject::createName("Transparency") } });
    auto groupOfNew = [](ContentGroupsFixture& fixture, const Key& key) -> PDFObject
    {
        QString errorText;
        if (!fixture.execute(PDFContentGroupCommands::createMakeTransparencyGroup(nodesOf(fixture, key, Kind::Path, 2)), &errorText))
        {
            return PDFObject::createString(errorText.toUtf8());
        }
        return groupOf(fixture, fixture.node(key, Kind::FormUse));
    };
    auto expected = [](bool isKnockout)
    {
        return Documents::createDictionaryObject({ { "S", PDFObject::createName("Transparency") }, { "I", PDFObject::createBool(false) }, { "K", PDFObject::createBool(isKnockout) } });
    };

    const QByteArray squares = "0 0 10 10 re f 5 5 10 10 re f";
    for (const auto& [entries, isKnockout] : std::vector<std::pair<Documents::DictionaryEntries, bool>>{ { { { "Group", knockout } }, true }, { { { "Group", plain } }, false }, { { }, false } })
    {
        ContentGroupsFixture fixture(formUsesDocument("/Fm0 Do", squares, entries));
        const Key form = Key::createForm(formOf(fixture, fixture.page(), "Fm0"));
        QVERIFY(fixture.loadContainer(form));
        QCOMPARE(groupOfNew(fixture, form), expected(isKnockout));
    }

    // The group of a page
    for (const bool isKnockout : { true, false })
    {
        ContentGroupsFixture fixture(formsDocument({ squares }, [](PDFDocumentBuilder*) { return Documents::DictionaryEntries(); },
                                                   [&knockout, &plain, isKnockout](PDFDocumentBuilder* builder, PDFObjectReference page)
        {
            builder->mergeTo(page, Documents::createDictionaryObject({ { "Group", isKnockout ? knockout : plain } }));
        }));
        const Key key = fixture.page();
        QCOMPARE(groupOfNew(fixture, key), expected(isKnockout));
    }
}

void ContentGroupsTest::makeGroupManyResourceObjects()
{
    // The command copies nothing: the form /Fm0 of the run draws 10 001 images of its own resources - more objects
    // than a fragment of the clipboard may hold (PDFContentFragment::MAXIMUM_OBJECTS = 10 000) -, and the group is
    // made all the same, with /Fm0 by reference and the new form as the only new object of the session
    QVERIFY(PDFContentFragment::MAXIMUM_OBJECTS == 10000);
    const int imageCount = 10001;
    PDFObjectReference drawing;
    const PDFDocument document = formsDocument({ "/Fm0 Do 0 0 10 10 re f" }, [&drawing, imageCount](PDFDocumentBuilder* builder)
    {
        Documents::DictionaryEntries images;
        QByteArray content;
        for (int i = 0; i < imageCount; ++i)
        {
            const QByteArray name = "I" + QByteArray::number(i);
            images.emplace_back(name, addImage(builder));
            content += '/' + name + " Do ";
        }
        const PDFObject form = addForm(builder, content, { { "Resources", Documents::createDictionaryObject({ { "XObject", Documents::createDictionaryObject(images) } }) } });
        drawing = form.getReference();
        return Documents::DictionaryEntries{ { "Fm0", form } };
    });

    ContentGroupsFixture fixture(document);
    const Key key = fixture.page();
    const PDFInteger objectNumberBefore = fixture.session()->getNextNewObjectNumber();

    QString errorText;
    QVERIFY2(fixture.execute(PDFContentGroupCommands::createMakeTransparencyGroup({ fixture.node(key, Kind::FormUse), fixture.node(key, Kind::Path) }), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.session()->getNextNewObjectNumber(), objectNumberBefore + 1);
    QCOMPARE(fixture.written(key), QByteArray("q /Fm1 Do Q"));

    const PDFObject group = formOfUse(fixture, fixture.node(key, Kind::FormUse));
    QVERIFY(formDictionary(group));
    QCOMPARE(contentOf(group), QByteArray("/Fm0 Do 0 0 10 10 re f"));
    const PDFDictionary* resources = formDictionary(group)->get("Resources").getDictionary();
    QCOMPARE(resources->getCount(), size_t(1));
    QCOMPARE(resources->get("XObject"), Documents::createDictionaryObject({ { "Fm0", PDFObject::createReference(drawing) } }));
}

void ContentGroupsTest::makeGroupComposited()
{
    // ISO 32000-2, 11.4.4, NOTE 5, shown by the renderer, which composites groups (PDFTransparencyRenderer): the
    // page is the same picture before and after the command.
    //  (1) Inside of a group, which is no knockout group and not isolated (the form of the page), over a green
    //      backdrop of that group: a red square and over it a blue one with the blend mode Multiply and the opacity
    //      0.6. The blue square of the new group is blended with the backdrop of the group (11.4.3) as before - only
    //      because the new group is NOT isolated: PDFTransparencyRenderer composites a group by its own /I (11.4.5;
    //      fixed by FX27a, decision 1 - the row rendererGroupIsolation), and an isolated group would give the blue
    //      square over a transparent backdrop, (0, 0, 1) at the point (6, 6). So this part fails on /I true of the
    //      new group too.
    const PDFObject plain = Documents::createDictionaryObject({ { "S", PDFObject::createName("Transparency") } });
    const PDFObject blend = Documents::createDictionaryObject({ { "BM", PDFObject::createName("Multiply") }, { "ca", PDFObject::createReal(0.6) } });
    const PDFDocument document = formUsesDocument("q 10 0 0 10 20 20 cm /Fm0 Do Q", "0 1 0 rg 0 0 10 10 re f 1 0 0 rg 1 1 4 4 re f q /GS0 gs 0 0 1 rg 3 3 4 4 re f Q",
                                                  { { "Group", plain }, { "Resources", Documents::createDictionaryObject({ { "ExtGState", Documents::createDictionaryObject({ { "GS0", blend } }) } }) } });
    ContentGroupsFixture fixture(document);
    const Key key = Key::createForm(formOf(fixture, fixture.page(), "Fm0"));
    QVERIFY(fixture.loadContainer(key));
    QString errorText;
    QVERIFY2(fixture.execute(PDFContentGroupCommands::createMakeTransparencyGroup({ fixture.node(key, Kind::Path, 1), fixture.node(key, Kind::Group) }), &errorText), qPrintable(errorText));
    QVERIFY2(fixture.written(key).endsWith("/Fm1 Do Q"), fixture.written(key).constData());

    PDFContentWriteResult result;
    PDFDocumentPointer written = fixture.writePagePreview(&result);
    QVERIFY(written);
    QImage expected = renderPageComposited(document);
    QImage actual = renderPageComposited(*written);

    // Multiply of blue (0, 0, 1) with the green backdrop (0, 1, 0) is black, with the opacity 0.6 over green:
    // (0, 0.4, 0) - the point (6, 6) of the form is the point (80, 80) of the page, the pixel (80, 120), in the blue
    // square outside of the red one. Multiply of blue with red is black too, over red: (0.4, 0, 0) - the point
    // (4, 4), the pixel (60, 140). The red square alone: the point (2, 2), the pixel (40, 160).
    const QColor overBackdrop(expected.pixel(80, 120));
    QVERIFY2(overBackdrop.red() <= 2 && qAbs(overBackdrop.green() - 102) <= 2 && overBackdrop.blue() <= 2, qPrintable(overBackdrop.name()));
    const QColor overRed(expected.pixel(60, 140));
    QVERIFY2(qAbs(overRed.red() - 102) <= 2 && overRed.green() <= 2 && overRed.blue() <= 2, qPrintable(overRed.name()));
    QVERIFY2(differentPixels(expected, actual, 1) == 0,
             qPrintable(QStringLiteral("%1 pixels differ; blue over the backdrop %2 / %3, blue over red %4 / %5, red only %6 / %7; the form: %8")
                        .arg(differentPixels(expected, actual, 1))
                        .arg(QColor(expected.pixel(80, 120)).name(), QColor(actual.pixel(80, 120)).name(), QColor(expected.pixel(60, 140)).name(), QColor(actual.pixel(60, 140)).name(),
                             QColor(expected.pixel(40, 160)).name(), QColor(actual.pixel(40, 160)).name(), QString::fromLatin1(fixture.written(key)))));

    //  (2) Inside of a KNOCKOUT group (the form of the page): a red square and over it a blue one with the opacity
    //      0.5. In a knockout group the blue square is composited with the backdrop of the group, not with the red
    //      one (11.4.6): the overlap is 0.5 blue over the white page, (0.5, 0.5, 1). The new group of the two squares
    //      is a knockout group as its parent - in a group, which is none, the overlap would be blue over red.
    const PDFObject knockout = Documents::createDictionaryObject({ { "S", PDFObject::createName("Transparency") }, { "K", PDFObject::createBool(true) } });
    const PDFObject half = Documents::createDictionaryObject({ { "ca", PDFObject::createReal(0.5) } });
    const PDFDocument knockoutDocument = formUsesDocument("q 10 0 0 10 20 20 cm /Fm0 Do Q", "1 0 0 rg 1 1 6 6 re f /GS0 gs 0 0 1 rg 4 4 5 5 re f",
                                                          { { "Group", knockout }, { "Resources", Documents::createDictionaryObject({ { "ExtGState", Documents::createDictionaryObject({ { "GS0", half } }) } }) } });
    ContentGroupsFixture inside(knockoutDocument);
    const Key form = Key::createForm(formOf(inside, inside.page(), "Fm0"));
    QVERIFY(inside.loadContainer(form));
    QVERIFY2(inside.execute(PDFContentGroupCommands::createMakeTransparencyGroup(nodesOf(inside, form, Kind::Path, 2)), &errorText), qPrintable(errorText));

    written = inside.writePagePreview(&result);
    QVERIFY(written);
    expected = renderPageComposited(knockoutDocument);
    actual = renderPageComposited(*written);

    // The point (5.5, 5.5) of the form is the point (75, 75) of the page, the pixel (75, 125): in both squares
    const QColor overlap(expected.pixel(75, 125));
    QVERIFY2(qAbs(overlap.red() - 128) <= 2 && qAbs(overlap.green() - 128) <= 2 && overlap.blue() >= 253, qPrintable(overlap.name()));
    QVERIFY2(differentPixels(expected, actual, 1) == 0,
             qPrintable(QStringLiteral("%1 pixels differ; overlap %2 / %3, red only %4 / %5, blue only %6 / %7, the box of the group outside of both %8 / %9")
                        .arg(differentPixels(expected, actual, 1))
                        .arg(QColor(expected.pixel(75, 125)).name(), QColor(actual.pixel(75, 125)).name(), QColor(expected.pixel(40, 160)).name(), QColor(actual.pixel(40, 160)).name(),
                             QColor(expected.pixel(105, 95)).name(), QColor(actual.pixel(105, 95)).name(), QColor(expected.pixel(100, 165)).name(), QColor(actual.pixel(100, 165)).name())));
}

void ContentGroupsTest::formContentByReference()
{
    // PDFContentFragment::createFormContent: the content of nodes for a new form of their container and its
    // resources by reference - the image and the path under their matrix, the path with its pattern; nothing of the
    // session changes, no object is made, and the bytes behind the last operation of the page (a comment) are no part
    // of it. The pattern is named by the state run in front of the path, which is no node of the content: the writer
    // gives it a name of its own (the prefix P and the smallest free number, 1).
    ContentGroupsFixture fixture(patternDocument("2 0 0 2 10 10 cm /Im1 Do /Pattern cs /P0 scn 0 0 20 20 re f\n% the end", { Pattern::Colored }));
    const Key key = fixture.page();
    const PDFObjectReference pattern = fixture.pattern(key, "P0");
    const PDFObject image = fixture.resource(key, Category::XObject, "Im1");
    QVERIFY(pattern.isValid() && image.isReference());
    const PDFContentContainerPointer before = fixture.session()->getContainer(key);
    const PDFInteger objectNumberBefore = fixture.session()->getNextNewObjectNumber();

    QString errorText = QStringLiteral("unset");
    const std::optional<PDFContentFragment::FormContent> content = PDFContentFragment::createFormContent(fixture.session(), { fixture.node(key, Kind::Image), fixture.node(key, Kind::Path) }, &errorText);
    QVERIFY2(content.has_value(), qPrintable(errorText));
    QCOMPARE(Documents::tokens(content->content), QByteArray("q 2 0 0 2 10 10 cm /Im1 Do Q q 2 0 0 2 10 10 cm /Pattern cs /P1 scn 0 0 20 20 re f Q"));
    QVERIFY(!content->content.contains("the end"));

    QCOMPARE(content->resources.size(), size_t(2));
    for (const PDFContentFragment::Resource& resource : content->resources)
    {
        if (resource.category == Category::Pattern)
        {
            QCOMPARE(resource.name, QByteArray("P1"));
            QCOMPARE(resource.value, PDFObject::createReference(pattern));
        }
        else
        {
            QCOMPARE(resource.category, Category::XObject);
            QCOMPARE(resource.name, QByteArray("Im1"));
            QCOMPARE(resource.value, image);
        }
    }

    QVERIFY(fixture.session()->getContainer(key) == before);
    QCOMPARE(fixture.session()->getNextNewObjectNumber(), objectNumberBefore);
    QCOMPARE(fixture.session()->getUndoStack()->getCount(), size_t(0));

    // Nodes of two containers, no node, no session: no value and no text of its own
    QVERIFY(!PDFContentFragment::createFormContent(fixture.session(), { }, &errorText).has_value());
    QCOMPARE(errorText, QString());
    QVERIFY(!PDFContentFragment::createFormContent(nullptr, { fixture.node(key, Kind::Path) }, &errorText).has_value());
}

void ContentGroupsTest::uncoloredCellNewPath()
{
    // ISO 32000-2, 8.7.3.3: the content of an uncolored tiling pattern "shall not explicitly specify any colours" -
    // the color comes from the object, which uses the pattern. Decision 3 of the fix wave of E4: a new path (a shape,
    // the pen) is made there WITHOUT its color operators - the colors of the appearance say only, whether the path
    // is filled and stroked; the line properties are written as everywhere ("q 1 w 0 J 0 j 10 M [ ] 0 d ... Q", the
    // defaults of PDFContentShapeAppearance).
    PDFContentPath path;
    path.addRectangle(QRectF(1, 1, 2, 2));
    PDFContentColorValue red;
    red.deviceSpace = "DeviceRGB";
    red.components = { 1.0, 0.0, 0.0 };
    PDFContentColorValue blue = red;
    blue.components = { 0.0, 0.0, 1.0 };
    PDFContentShapeAppearance filled;
    filled.fillColor = red;
    PDFContentShapeAppearance both = filled;
    both.strokeColor = blue;

    ContentGroupsFixture fixture(cellsDocument());
    const std::pair<Key, Key> cells = loadCells(fixture);
    QVERIFY(cells.first.isValid() && cells.second.isValid());
    QCOMPARE(fixture.written(cells.first), QByteArray("0 0 6 6 re f"));

    QString errorText;
    QVERIFY2(fixture.execute(PDFContentShapeCommands::createAddPath(fixture.node(cells.first, Kind::Root), -1, path, filled), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(cells.first), QByteArray("0 0 6 6 re f q 1 w 0 J 0 j 10 M [ ] 0 d 1 1 2 2 re f Q"));
    const PDFContentNodeReference added = fixture.node(cells.first, Kind::Path, 1);
    QVERIFY(added.isValid());
    QVERIFY(!fixture.overrideColor(added, false).has_value());
    QVERIFY(!fixture.overrideColor(added, true).has_value());

    // Filled and stroked: B, and still no color
    QVERIFY2(fixture.execute(PDFContentShapeCommands::createAddPath(fixture.node(cells.first, Kind::Root), -1, path, both), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(cells.first), QByteArray("0 0 6 6 re f q 1 w 0 J 0 j 10 M [ ] 0 d 1 1 2 2 re f Q q 1 w 0 J 0 j 10 M [ ] 0 d 1 1 2 2 re B Q"));

    // Undo takes the path away, redo makes it again without a color
    QVERIFY(fixture.session()->undo().has_value());
    QCOMPARE(fixture.written(cells.first), QByteArray("0 0 6 6 re f q 1 w 0 J 0 j 10 M [ ] 0 d 1 1 2 2 re f Q"));
    QVERIFY(fixture.session()->redo().has_value());
    QCOMPARE(fixture.written(cells.first), QByteArray("0 0 6 6 re f q 1 w 0 J 0 j 10 M [ ] 0 d 1 1 2 2 re f Q q 1 w 0 J 0 j 10 M [ ] 0 d 1 1 2 2 re B Q"));

    // The cell of a COLORED pattern (/PaintType 1) gets the colors: the stroke color, then the fill color (the order
    // of the properties)
    QVERIFY2(fixture.execute(PDFContentShapeCommands::createAddPath(fixture.node(cells.second, Kind::Root), -1, path, both), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(cells.second), QByteArray("1 0 0 rg 0 0 5 5 re f 0 0 1 rg 5 5 5 5 re f q 0 0 1 RG 1 0 0 rg 1 w 0 J 0 j 10 M [ ] 0 d 1 1 2 2 re B Q"));
}

void ContentGroupsTest::uncoloredCellSetColor()
{
    // The color of an object of the cell. set_appearance of stage E0 knows nothing of the cell: the one check of the
    // engine refuses it.
    verifyRefusedInUncoloredCell([](ContentGroupsFixture& fixture, const Key& cell)
    {
        PDFContentStateValue blue;
        blue.kind = PDFContentStateValue::Kind::Color;
        blue.color.deviceSpace = "DeviceRGB";
        blue.color.components = { 0.0, 0.0, 1.0 };
        return Factory::createSetAppearance({ fixture.node(cell, Kind::Path) }, { { Property::FillColor, blue } });
    });

    // set_color of P41 has no check and no text of its own (P43c's request 3: one rule, one text): the same check
    // of the engine refuses it with the same text, the model unchanged
    verifyRefusedInUncoloredCell([](ContentGroupsFixture& fixture, const Key& cell)
    {
        const PDFContentColor blue{ PDFContentColorSpace::createDevice(PDFContentColorFamily::DeviceRGB), { 0.0, 0.0, 1.0 } };
        return PDFContentColorCommands::createSetColor({ fixture.node(cell, Kind::Path) }, blue, std::nullopt);
    });
}

void ContentGroupsTest::uncoloredCellImage()
{
    // 8.7.3.3: the cell "may paint an image mask ... but no other kind of image" - a new image has its colors
    verifyRefusedInUncoloredCell([](ContentGroupsFixture& fixture, const Key& cell)
    {
        QImage image(2, 1, QImage::Format_RGB888);
        image.fill(Qt::red);
        QString errorText;
        const PDFContentImageSourcePointer source = PDFContentImageFactory::create(image, &errorText);
        return source ? PDFContentImageCommands::createAddImage(fixture.node(cell, Kind::Root), -1, source, QTransform(4, 0, 0, 4, 1, 1), false) : PDFContentCommandPointer();
    });
}

void ContentGroupsTest::uncoloredCellImageMask()
{
    // An image mask is allowed in the cell (8.7.3.3), another image is not: a copy of the mask inside of the cell is
    // taken, a copy of the gray image (which a broken document has there) is refused
    ContentGroupsFixture fixture(Documents::createDocument("/CS0 cs 1 0 0 /P0 scn 0 0 50 50 re f", [](PDFDocumentBuilder* builder)
    {
        const PDFObject mask = Documents::addStreamObject(builder, { { "Type", PDFObject::createName("XObject") }, { "Subtype", PDFObject::createName("Image") },
                                                                     { "Width", PDFObject::createInteger(1) }, { "Height", PDFObject::createInteger(1) },
                                                                     { "ImageMask", PDFObject::createBool(true) }, { "BitsPerComponent", PDFObject::createInteger(1) } }, QByteArray(1, '\x00'));
        const PDFObject images = Documents::createDictionaryObject({ { "Mk1", mask }, { "Im1", addImage(builder) } });
        const PDFObject pattern = Documents::addStreamObject(builder, { { "Type", PDFObject::createName("Pattern") }, { "PatternType", PDFObject::createInteger(1) },
                                                                        { "PaintType", PDFObject::createInteger(2) }, { "TilingType", PDFObject::createInteger(1) },
                                                                        { "BBox", Documents::createIntegerArrayObject({ 0, 0, 10, 10 }) },
                                                                        { "XStep", PDFObject::createInteger(10) }, { "YStep", PDFObject::createInteger(10) },
                                                                        { "Resources", Documents::createDictionaryObject({ { "XObject", images } }) } },
                                                             "q 2 0 0 2 0 0 cm /Mk1 Do Q q 2 0 0 2 4 4 cm /Im1 Do Q");
        PDFDictionaryBuilder resources;
        resources.addEntry(PDFInplaceOrMemoryString("Pattern"), Documents::createDictionaryObject({ { "P0", pattern } }));
        resources.addEntry(PDFInplaceOrMemoryString("ColorSpace"), Documents::createDictionaryObject({ { "CS0", Documents::createArrayObject({ PDFObject::createName("Pattern"), PDFObject::createName("DeviceRGB") }) } }));
        return resources;
    }));
    const Key key = fixture.page();
    const Key cell = Key::createPatternCell(fixture.pattern(key, "P0"));
    QVERIFY(fixture.loadContainer(cell));
    QVERIFY(fixture.session()->getContainer(cell)->isColorIgnored());
    const PDFContentNodeReference root = fixture.node(cell, Kind::Root);
    const std::vector<PDFContentNodeReference> groups = nodesOf(fixture, cell, Kind::Group, 2);
    QVERIFY(groups[0].isValid() && groups[1].isValid());

    QString errorText;
    QVERIFY2(fixture.execute(Factory::createCopy({ groups[0] }, root, -1, QTransform::fromTranslate(1.0, 0.0)), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.session()->getUndoStack()->getCount(), size_t(1));
    const QByteArray before = fixture.written(cell);

    QVERIFY(!fixture.execute(Factory::createCopy({ groups[1] }, root, -1, QTransform::fromTranslate(1.0, 0.0)), &errorText));
    QCOMPARE(errorText, uncoloredText());
    QCOMPARE(fixture.written(cell), before);
    QCOMPARE(fixture.session()->getUndoStack()->getCount(), size_t(1));
}

void ContentGroupsTest::uncoloredCellText()
{
    // A new text with a color
    verifyRefusedInUncoloredCell([](ContentGroupsFixture& fixture, const Key& cell)
    {
        PDFContentNewTextOptions options;
        options.fontSize = 4.0;
        options.fillColor.deviceSpace = "DeviceRGB";
        options.fillColor.components = { 1.0, 0.0, 0.0 };
        return PDFContentTextCommands::createAddText(fixture.node(cell, Kind::Root), -1, QPointF(1, 1), QStringLiteral("a"), options);
    });
}

void ContentGroupsTest::uncoloredCellTextPart()
{
    // The color of a PART of a text (the card Text): refused as the color of a whole object is; a property of the
    // part, which is no color, is taken
    ContentGroupsFixture fixture(Documents::createDocument("/CS0 cs 1 0 0 /P0 scn 0 0 50 50 re f", [](PDFDocumentBuilder* builder)
    {
        const PDFObject fonts = Documents::createDictionaryObject({ { "F1", Documents::addSimpleFontObject(builder) } });
        const PDFObject pattern = Documents::addStreamObject(builder, { { "Type", PDFObject::createName("Pattern") }, { "PatternType", PDFObject::createInteger(1) },
                                                                        { "PaintType", PDFObject::createInteger(2) }, { "TilingType", PDFObject::createInteger(1) },
                                                                        { "BBox", Documents::createIntegerArrayObject({ 0, 0, 10, 10 }) },
                                                                        { "XStep", PDFObject::createInteger(10) }, { "YStep", PDFObject::createInteger(10) },
                                                                        { "Resources", Documents::createDictionaryObject({ { "Font", fonts } }) } },
                                                             "BT /F1 4 Tf 1 2 Td (AB) Tj ET");
        PDFDictionaryBuilder resources;
        resources.addEntry(PDFInplaceOrMemoryString("Pattern"), Documents::createDictionaryObject({ { "P0", pattern } }));
        resources.addEntry(PDFInplaceOrMemoryString("ColorSpace"), Documents::createDictionaryObject({ { "CS0", Documents::createArrayObject({ PDFObject::createName("Pattern"), PDFObject::createName("DeviceRGB") }) } }));
        return resources;
    }));
    const Key key = fixture.page();
    const Key cell = Key::createPatternCell(fixture.pattern(key, "P0"));
    QVERIFY(fixture.loadContainer(cell));
    QVERIFY(fixture.session()->getContainer(cell)->isColorIgnored());
    const PDFContentNodeReference text = fixture.node(cell, Kind::TextObject);
    QVERIFY(text.isValid());
    const QByteArray before = fixture.written(cell);

    PDFContentTextProperties colored;
    colored.fillColor = PDFContentColorValue();
    colored.fillColor->deviceSpace = "DeviceRGB";
    colored.fillColor->components = { 1.0, 0.0, 0.0 };

    QString errorText;
    QVERIFY(!fixture.execute(PDFContentTextCommands::createSetTextProperties(text, 1, 1, colored), &errorText));
    QCOMPARE(errorText, uncoloredText());
    QCOMPARE(fixture.written(cell), before);
    QCOMPARE(fixture.session()->getUndoStack()->getCount(), size_t(0));

    // A property of the part, which is no color, is taken
    PDFContentTextProperties spaced;
    spaced.characterSpacing = 1.0;
    QVERIFY2(fixture.execute(PDFContentTextCommands::createSetTextProperties(text, 1, 1, spaced), &errorText), qPrintable(errorText));
    QVERIFY(fixture.written(cell) != before);
    QVERIFY2(!hasColorOperator(fixture.written(cell)), fixture.written(cell).constData());
}

void ContentGroupsTest::uncoloredCellShading()
{
    // ISO 32000-2, 8.6.8: sh is ignored in the cell of an uncolored pattern. A broken document has one there: a copy
    // of it inside of the cell (a new sh) is refused, a move of the one, which is there, is taken (nothing new is
    // painted with colors of its own)
    ContentGroupsFixture fixture(Documents::createDocument("/CS0 cs 1 0 0 /P0 scn 0 0 50 50 re f", [](PDFDocumentBuilder* builder)
    {
        const PDFObject shadings = Documents::createDictionaryObject({ { "Sh0", axial(exponential({ 1, 0, 0 }, { 0, 0, 1 }, 1)) } });
        const PDFObject pattern = Documents::addStreamObject(builder, { { "Type", PDFObject::createName("Pattern") }, { "PatternType", PDFObject::createInteger(1) },
                                                                        { "PaintType", PDFObject::createInteger(2) }, { "TilingType", PDFObject::createInteger(1) },
                                                                        { "BBox", Documents::createIntegerArrayObject({ 0, 0, 10, 10 }) },
                                                                        { "XStep", PDFObject::createInteger(10) }, { "YStep", PDFObject::createInteger(10) },
                                                                        { "Resources", Documents::createDictionaryObject({ { "Shading", shadings } }) } },
                                                             "q 0 0 5 5 re W n /Sh0 sh Q 0 0 6 6 re f");
        PDFDictionaryBuilder resources;
        resources.addEntry(PDFInplaceOrMemoryString("Pattern"), Documents::createDictionaryObject({ { "P0", pattern } }));
        resources.addEntry(PDFInplaceOrMemoryString("ColorSpace"), Documents::createDictionaryObject({ { "CS0", Documents::createArrayObject({ PDFObject::createName("Pattern"), PDFObject::createName("DeviceRGB") }) } }));
        return resources;
    }));
    const Key key = fixture.page();
    const Key cell = Key::createPatternCell(fixture.pattern(key, "P0"));
    QVERIFY(fixture.loadContainer(cell));
    QVERIFY(fixture.session()->getContainer(cell)->isColorIgnored());
    const PDFContentNodeReference group = fixture.node(cell, Kind::Group);
    QVERIFY(group.isValid() && fixture.node(cell, Kind::Shading).isValid());
    const QByteArray before = fixture.written(cell);

    QString errorText;
    QVERIFY(!fixture.execute(Factory::createCopy({ group }, fixture.node(cell, Kind::Root), -1, QTransform::fromTranslate(1.0, 0.0)), &errorText));
    QCOMPARE(errorText, uncoloredText());
    QCOMPARE(fixture.written(cell), before);
    QCOMPARE(fixture.session()->getUndoStack()->getCount(), size_t(0));

    QVERIFY2(fixture.execute(Factory::createTransform({ group }, QTransform::fromTranslate(1.0, 0.0)), &errorText), qPrintable(errorText));
    QVERIFY(fixture.written(cell) != before);
    QCOMPARE(fixture.session()->getUndoStack()->getCount(), size_t(1));
}

void ContentGroupsTest::uncoloredCellPaste()
{
    // Content of a page pasted into the cell brings its color operators (8.6.8: rg and the others are ignored in the
    // cell - what the paste shows would not be painted)
    verifyRefusedInUncoloredCell([](ContentGroupsFixture& fixture, const Key& cell)
    {
        ContentGroupsFixture source(plainDocument("1 0 0 rg 1 1 2 2 re f"));
        const Key sourceKey = source.page();
        QString errorText;
        const std::optional<PDFContentFragment> fragment = PDFContentFragment::create(source.session(), { source.node(sourceKey, Kind::Path) }, QRectF(1, 1, 2, 2), &errorText);
        return fragment ? Factory::createPaste(*fragment, fixture.node(cell, Kind::Root), -1, QTransform()) : PDFContentCommandPointer();
    });
}

void ContentGroupsTest::uncoloredCellCopy()
{
    // R22, section 4, item 10. A copy (Duplicate) of an object of the cell inside of the cell sets no color - the
    // copy takes the color of the object, which uses the pattern, as its source does (ISO 32000-2, 8.7.3.3) -, so
    // the one check of the engine lets it pass: the copy under its matrix, no color operator.
    ContentGroupsFixture fixture(cellsDocument());
    const std::pair<Key, Key> cells = loadCells(fixture);
    QVERIFY(cells.first.isValid() && cells.second.isValid());
    QCOMPARE(fixture.written(cells.first), QByteArray("0 0 6 6 re f"));

    QString errorText;
    QVERIFY2(fixture.execute(Factory::createCopy({ fixture.node(cells.first, Kind::Path) }, fixture.node(cells.first, Kind::Root), -1, QTransform::fromTranslate(3.0, 4.0)), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(cells.first), QByteArray("0 0 6 6 re f q 1 0 0 1 3 4 cm 0 0 6 6 re f Q"));
    QCOMPARE(fixture.session()->getUndoStack()->getCount(), size_t(1));

    // A copy of an object of the PAGE into the cell brings its color - the second square of the page is filled with
    // the colored pattern /PC ("/Pattern cs /PC scn 110 10 80 80 re f"), and the copy sets what its place does not
    // give it (R-2): refused by the same check with its text, the cell unchanged
    const QByteArray before = fixture.written(cells.first);
    const PDFContentContainerPointer containerBefore = fixture.session()->getContainer(cells.first);
    QVERIFY(!fixture.execute(Factory::createCopy({ fixture.node(fixture.page(), Kind::Path, 1) }, fixture.node(cells.first, Kind::Root), -1, QTransform()), &errorText));
    QCOMPARE(errorText, uncoloredText());
    QCOMPARE(fixture.written(cells.first), before);
    QVERIFY(fixture.session()->getContainer(cells.first) == containerBefore);
    QCOMPARE(fixture.session()->getUndoStack()->getCount(), size_t(1));
}

void ContentGroupsTest::uncoloredCellAccepted()
{
    // What sets no color is taken as in every other content: a move, a group, a delete
    ContentGroupsFixture fixture(cellsDocument());
    const std::pair<Key, Key> cells = loadCells(fixture);
    const Key cell = cells.first;
    QVERIFY(cell.isValid());
    const PDFContentNodeReference path = fixture.node(cell, Kind::Path);
    QCOMPARE(fixture.written(cell), QByteArray("0 0 6 6 re f"));

    QString errorText;
    QVERIFY2(fixture.execute(Factory::createTransform({ path }, QTransform::fromTranslate(3.0, 4.0)), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(cell), QByteArray("q 1 0 0 1 3 4 cm 0 0 6 6 re f Q"));
    QVERIFY2(fixture.execute(Factory::createGroup({ path }), &errorText), qPrintable(errorText));
    QVERIFY2(fixture.execute(Factory::createDelete({ path }), &errorText), qPrintable(errorText));
    QVERIFY(!fixture.node(cell, Kind::Path).isValid());
    QCOMPARE(fixture.session()->getUndoStack()->getCount(), size_t(3));
}

void ContentGroupsTest::readExponential()
{
    // ISO 32000-2, 7.10.3: y = C0 + x^N (C1 - C0); 8.7.4.5.3: the parameter runs over /Domain (default [0 1]) from
    // the start to the end of the axis, /Extend defaults to [false false]
    const std::optional<PDFContentShadingModel> model = readShading(axial(exponential({ 1, 0, 0 }, { 0, 0, 1 }, 2)));
    QVERIFY(model.has_value());
    QVERIFY(model->isEditable && model->isExact);
    QCOMPARE(model->shadingType, 2);
    QVERIFY(model->isAxial() && !model->isRadial());
    QCOMPARE(model->start, QPointF(0, 0));
    QCOMPARE(model->end, QPointF(100, 0));
    QVERIFY(!model->isExtendedBefore && !model->isExtendedAfter);
    QCOMPARE(model->space.family, PDFContentColorFamily::DeviceRGB);
    QCOMPARE(stopsText(model->stops), QByteArray("0:[1 0 0]^2 | 1:[0 0 1]^1"));

    // 8.7.4.5.4: /Coords [x0 y0 r0 x1 y1 r1] of a radial shading; /Extend [before after]
    const PDFObject extend = Documents::createArrayObject({ PDFObject::createBool(true), PDFObject::createBool(false) });
    const std::optional<PDFContentShadingModel> radial = readShading(shadingObject(3, PDFObject::createName("DeviceRGB"), { 10, 20, 5, 30, 40, 50 }, exponential({ 1, 0, 0 }, { 0, 0, 1 }, 1), { { "Extend", extend } }));
    QVERIFY(radial.has_value());
    QVERIFY(radial->isEditable && radial->isExact && radial->isRadial());
    QCOMPARE(radial->start, QPointF(10, 20));
    QCOMPARE(radial->startRadius, 5.0);
    QCOMPARE(radial->end, QPointF(30, 40));
    QCOMPARE(radial->endRadius, 50.0);
    QVERIFY(radial->isExtendedBefore && !radial->isExtendedAfter);
    QCOMPARE(stopsText(radial->stops), QByteArray("0:[1 0 0]^1 | 1:[0 0 1]^1"));

    // A function, whose domain contains the domain of the shading (8.7.4.5.3: "a superset"), is the same function
    const std::optional<PDFContentShadingModel> wide = readShading(axial(exponential({ 1, 0, 0 }, { 0, 0, 1 }, 2, { -1, 3 })));
    QVERIFY(wide && wide->isExact);
    QCOMPARE(stopsText(wide->stops), QByteArray("0:[1 0 0]^2 | 1:[0 0 1]^1"));
}

void ContentGroupsTest::readExponentialDefaults()
{
    // ISO 32000-2, 7.10.3, the table of the entries of a type 2 function: C0 defaults to [0.0], C1 to [1.0]
    const std::optional<PDFContentShadingModel> model = readShading(axial(exponential({ }, { }, 1), "DeviceGray"));
    QVERIFY(model && model->isEditable && model->isExact);
    QCOMPARE(model->space.family, PDFContentColorFamily::DeviceGray);
    QCOMPARE(stopsText(model->stops), QByteArray("0:[0]^1 | 1:[1]^1"));
}

void ContentGroupsTest::readStitching()
{
    // ISO 32000-2, 7.10.4: k functions over the subdomains [0, 0.25), [0.25, 0.5), [0.5, 1], each encoded onto [0 1]:
    // red -> green, green -> blue (N = 3), blue -> white. The stops at a bound have the same color: one stop each.
    const PDFObject function = stitching({ exponential({ 1, 0, 0 }, { 0, 1, 0 }, 1), exponential({ 0, 1, 0 }, { 0, 0, 1 }, 3), exponential({ 0, 0, 1 }, { 1, 1, 1 }, 1) },
                                         { 0.25, 0.5 }, { 0, 1, 0, 1, 0, 1 });
    const std::optional<PDFContentShadingModel> model = readShading(axial(function));
    QVERIFY(model && model->isEditable && model->isExact);
    QCOMPARE(stopsText(model->stops), QByteArray("0:[1 0 0]^1 | 0.25:[0 1 0]^3 | 0.5:[0 0 1]^1 | 1:[1 1 1]^1"));
}

void ContentGroupsTest::readStitchingHardEdge()
{
    // Two constant pieces: the color jumps at the bound - two stops of one offset
    const PDFObject function = stitching({ exponential({ 1, 0, 0 }, { 1, 0, 0 }, 1), exponential({ 0, 0, 1 }, { 0, 0, 1 }, 1) }, { 0.4 }, { 0, 1, 0, 1 });
    const std::optional<PDFContentShadingModel> model = readShading(axial(function));
    QVERIFY(model && model->isEditable && model->isExact);
    QCOMPARE(stopsText(model->stops), QByteArray("0:[1 0 0]^1 | 0.4:[1 0 0]^1 | 0.4:[0 0 1]^1 | 1:[0 0 1]^1"));

    // Two equal bounds inside of the domain: no input reaches the piece between them (green), it is skipped
    const PDFObject skipped = stitching({ exponential({ 1, 0, 0 }, { 1, 0, 0 }, 1), exponential({ 0, 1, 0 }, { 0, 1, 0 }, 1), exponential({ 0, 0, 1 }, { 0, 0, 1 }, 1) },
                                        { 0.4, 0.4 }, { 0, 1, 0, 1, 0, 1 });
    const std::optional<PDFContentShadingModel> skippedModel = readShading(axial(skipped));
    QVERIFY(skippedModel && skippedModel->isExact);
    QCOMPARE(stopsText(skippedModel->stops), QByteArray("0:[1 0 0]^1 | 0.4:[1 0 0]^1 | 0.4:[0 0 1]^1 | 1:[0 0 1]^1"));
}

void ContentGroupsTest::readStitchingReversed()
{
    // ISO 32000-2, 7.10.4: /Encode [1 0] maps the subdomain backward onto the piece. With N = 1 the piece is linear
    // and its ends are swapped: blue at the start, red at the end.
    const std::optional<PDFContentShadingModel> linear = readShading(axial(stitching({ exponential({ 1, 0, 0 }, { 0, 0, 1 }, 1) }, { }, { 1, 0 })));
    QVERIFY(linear && linear->isEditable && linear->isExact);
    QCOMPARE(stopsText(linear->stops), QByteArray("0:[0 0 1]^1 | 1:[1 0 0]^1"));

    // N = 1 with any pair of /Encode is still linear: the ends are the values at 0.25 and at 0.75 (C0 + x (C1 - C0):
    // red 1 - 0.25 and 1 - 0.75, blue 0.25 and 0.75)
    const std::optional<PDFContentShadingModel> part = readShading(axial(stitching({ exponential({ 1, 0, 0 }, { 0, 0, 1 }, 1) }, { }, { 0.25, 0.75 })));
    QVERIFY(part && part->isExact);
    QCOMPARE(stopsText(part->stops), QByteArray("0:[0.75 0 0.25]^1 | 1:[0.25 0 0.75]^1"));

    // With N = 2 the reversed piece is (1 - s)^2 - no exponential of the offset s: sampled. The stop j has the offset
    // s = j / 15 and the color red 1 - (1 - s)^2, blue (1 - s)^2: at j = 5 red 5/9, blue 4/9.
    const std::optional<PDFContentShadingModel> sampled = readShading(axial(stitching({ exponential({ 1, 0, 0 }, { 0, 0, 1 }, 2) }, { }, { 1, 0 })));
    QVERIFY(sampled && sampled->isEditable);
    QVERIFY(!sampled->isExact);
    QCOMPARE(sampled->stops.size(), size_t(16));
    QCOMPARE(stopsText({ sampled->stops[0] }), QByteArray("0:[0 0 1]^1"));
    QVERIFY(std::abs(sampled->stops[5].offset - 1.0 / 3.0) < 1e-12);
    QVERIFY(std::abs(sampled->stops[5].color[0] - 5.0 / 9.0) < 1e-12);
    QCOMPARE(sampled->stops[5].color[1], 0.0);
    QVERIFY(std::abs(sampled->stops[5].color[2] - 4.0 / 9.0) < 1e-12);
    QCOMPARE(stopsText({ sampled->stops[15] }), QByteArray("1:[1 0 0]^1"));
}

void ContentGroupsTest::readDomain()
{
    // ISO 32000-2, 8.7.4.5.3: the offset of a point of the axis is (t - t0) / (t1 - t0). /Domain [2 4], a stitching
    // function of the same domain with /Bounds [2.5]: (2.5 - 2) / (4 - 2) = 0.25.
    const PDFObject function = stitching({ exponential({ 1, 0, 0 }, { 0, 1, 0 }, 1), exponential({ 0, 1, 0 }, { 0, 0, 1 }, 1) }, { 2.5 }, { 0, 1, 0, 1 }, { 2, 4 });
    const std::optional<PDFContentShadingModel> model = readShading(axial(function, "DeviceRGB", { { "Domain", Documents::createNumberArrayObject({ 2, 4 }) } }));
    QVERIFY(model && model->isEditable && model->isExact);
    QCOMPARE(stopsText(model->stops), QByteArray("0:[1 0 0]^1 | 0.25:[0 1 0]^1 | 1:[0 0 1]^1"));

    // A type 2 function does not scale its input by /Domain (7.10.3: y = C0 + x^N (C1 - C0) for the input itself).
    // /Domain [2 4], C0 [0], C1 [0.1], N = 1: the ends are 0 + 2 x 0.1 = 0.2 and 0 + 4 x 0.1 = 0.4, linear between.
    const PDFObject domain = Documents::createNumberArrayObject({ 2, 4 });
    const std::optional<PDFContentShadingModel> linear = readShading(axial(exponential({ 0 }, { 0.1 }, 1, { 2, 4 }), "DeviceGray", { { "Domain", domain } }));
    QVERIFY(linear && linear->isEditable && linear->isExact);
    QCOMPARE(stopsText(linear->stops), QByteArray("0:[0.2]^1 | 1:[0.4]^1"));

    // The same with C1 [0.05] and N = 2: y = 0.05 t^2 - 0.2 at t = 2, 0.8 at t = 4, and no exponential of the offset:
    // sampled. The stop 5 is at t = 2 + 2 x 5 / 15 = 8/3: 0.05 x 64/9 = 0.3555...
    const std::optional<PDFContentShadingModel> sampled = readShading(axial(exponential({ 0 }, { 0.05 }, 2, { 2, 4 }), "DeviceGray", { { "Domain", domain } }));
    QVERIFY(sampled && sampled->isEditable);
    QVERIFY(!sampled->isExact);
    QCOMPARE(sampled->stops.size(), size_t(16));
    QVERIFY(std::abs(sampled->stops[0].color[0] - 0.2) < 1e-12);
    QVERIFY(std::abs(sampled->stops[5].color[0] - 0.05 * 64.0 / 9.0) < 1e-12);
    QVERIFY(std::abs(sampled->stops[15].color[0] - 0.8) < 1e-12);

    // A domain of two equal numbers has no offsets: not editable
    const std::optional<PDFContentShadingModel> empty = readShading(axial(exponential({ 0 }, { 1 }, 1, { 0, 4 }), "DeviceGray", { { "Domain", Documents::createNumberArrayObject({ 3, 3 }) } }));
    QVERIFY(empty && !empty->isEditable);
    QCOMPARE(empty->shadingType, 2);
}

void ContentGroupsTest::readComponentArray()
{
    // ISO 32000-2, 8.7.4.5.3: /Function may be an array of n functions with one output each. Three linear ones: red
    // 1 -> 0, green 0 -> 0, blue 0 -> 1.
    const PDFObject linear = Documents::createArrayObject({ exponential({ 1 }, { 0 }, 1), exponential({ 0 }, { 0 }, 1), exponential({ 0 }, { 1 }, 1) });
    const std::optional<PDFContentShadingModel> model = readShading(axial(linear));
    QVERIFY(model && model->isEditable && model->isExact);
    QCOMPARE(stopsText(model->stops), QByteArray("0:[1 0 0]^1 | 1:[0 0 1]^1"));

    // Different exponents are no piece of one exponent: sampled. At the offset 1/3 red is 1 - (1/3)^2 = 8/9, blue 1/3.
    const PDFObject different = Documents::createArrayObject({ exponential({ 1 }, { 0 }, 2), exponential({ 0 }, { 0 }, 1), exponential({ 0 }, { 1 }, 1) });
    const std::optional<PDFContentShadingModel> sampled = readShading(axial(different));
    QVERIFY(sampled && sampled->isEditable);
    QVERIFY(!sampled->isExact);
    QCOMPARE(sampled->stops.size(), size_t(16));
    QVERIFY(std::abs(sampled->stops[5].color[0] - 8.0 / 9.0) < 1e-12);
    QVERIFY(std::abs(sampled->stops[5].color[2] - 1.0 / 3.0) < 1e-12);

    // Two functions for three components: the shading cannot be read
    const PDFObject two = Documents::createArrayObject({ exponential({ 1 }, { 0 }, 1), exponential({ 0 }, { 1 }, 1) });
    const std::optional<PDFContentShadingModel> wrong = readShading(axial(two));
    QVERIFY(wrong && !wrong->isEditable);
}

void ContentGroupsTest::readSampled()
{
    // A PostScript calculator function { dup mul } (ISO 32000-2, 7.10.5) in DeviceGray: 16 stops, the stop j at the
    // offset j / 15 with the color (j / 15)^2, each with the exponent 1
    const std::optional<PDFContentShadingModel> model = readShading([](PDFDocumentBuilder* builder)
    {
        const PDFObject function = Documents::addStreamObject(builder, { { "FunctionType", PDFObject::createInteger(4) },
                                                                         { "Domain", Documents::createIntegerArrayObject({ 0, 1 }) },
                                                                         { "Range", Documents::createIntegerArrayObject({ 0, 1 }) } }, "{ dup mul }");
        return axial(function, "DeviceGray");
    });
    QVERIFY(model && model->isEditable);
    QVERIFY(!model->isExact);
    QCOMPARE(model->stops.size(), size_t(PDFShadingWriter::SAMPLED_STOPS));
    QCOMPARE(PDFShadingWriter::SAMPLED_STOPS, 16);
    for (int j = 0; j < 16; ++j)
    {
        const PDFContentShadingStop& stop = model->stops[size_t(j)];
        const PDFReal offset = PDFReal(j) / 15.0;
        QVERIFY2(std::abs(stop.offset - offset) < 1e-12, qPrintable(QString::number(j)));
        QCOMPARE(stop.color.size(), size_t(1));
        // The calculator computes with the precision of float
        QVERIFY2(std::abs(stop.color[0] - offset * offset) < 1e-6, qPrintable(QString::number(j)));
        QCOMPARE(stop.exponent, 1.0);
    }
    QVERIFY(std::abs(model->stops[1].color[0] - 0.00444) < 1e-5);
    QVERIFY(std::abs(model->stops[2].color[0] - 0.01778) < 1e-5);
    QCOMPARE(model->stops[15].color[0], 1.0);
}

void ContentGroupsTest::readOtherTypes()
{
    // ISO 32000-2, 8.7.4.3: the types 1 (function-based) and 4 - 7 (meshes: streams) are read as far as the type
    const std::optional<PDFContentShadingModel> functionBased = readShading(Documents::createDictionaryObject({ { "ShadingType", PDFObject::createInteger(1) },
                                                                                                                 { "ColorSpace", PDFObject::createName("DeviceRGB") } }));
    QVERIFY(functionBased.has_value());
    QCOMPARE(functionBased->shadingType, 1);
    QVERIFY(!functionBased->isEditable && !functionBased->isExact && functionBased->stops.empty());

    for (const int type : { 4, 5, 6, 7 })
    {
        const std::optional<PDFContentShadingModel> mesh = readShading([type](PDFDocumentBuilder* builder)
        {
            return Documents::addStreamObject(builder, { { "ShadingType", PDFObject::createInteger(type) }, { "ColorSpace", PDFObject::createName("DeviceRGB") } }, QByteArray());
        });
        QVERIFY2(mesh.has_value(), qPrintable(QString::number(type)));
        QCOMPARE(mesh->shadingType, type);
        QVERIFY(!mesh->isEditable);
    }

    // No shading: a dictionary without /ShadingType, a type out of 1 ... 7, a number
    QString errorText;
    QVERIFY(!readShading(Documents::createDictionaryObject({ { "ColorSpace", PDFObject::createName("DeviceRGB") } }), &errorText));
    QCOMPARE(errorText, QStringLiteral("The object is not a shading."));
    QVERIFY(!readShading(Documents::createDictionaryObject({ { "ShadingType", PDFObject::createInteger(8) } })));
    QVERIFY(!readShading(Documents::createDictionaryObject({ { "ShadingType", PDFObject::createInteger(0) } })));

    // An axial shading, which cannot be edited: no function; /Coords of three numbers; an Indexed space (8.7.4.4:
    // not with a function); a function with two outputs for three components
    const PDFObject noFunction = Documents::createDictionaryObject({ { "ShadingType", PDFObject::createInteger(2) }, { "ColorSpace", PDFObject::createName("DeviceRGB") },
                                                                     { "Coords", Documents::createIntegerArrayObject({ 0, 0, 100, 0 }) } });
    const std::optional<PDFContentShadingModel> without = readShading(noFunction);
    QVERIFY(without && without->isAxial() && !without->isEditable);

    const std::optional<PDFContentShadingModel> shortCoords = readShading(shadingObject(2, PDFObject::createName("DeviceRGB"), { 0, 0, 100 }, exponential({ 1, 0, 0 }, { 0, 0, 1 }, 1)));
    QVERIFY(shortCoords && !shortCoords->isEditable);

    const PDFObject indexed = Documents::createArrayObject({ PDFObject::createName("Indexed"), PDFObject::createName("DeviceRGB"), PDFObject::createInteger(1), PDFObject::createString(QByteArray("\x00\x00\x00\xFF\xFF\xFF", 6)) });
    const std::optional<PDFContentShadingModel> indexedModel = readShading(shadingObject(2, indexed, { 0, 0, 100, 0 }, exponential({ 0 }, { 1 }, 1)));
    QVERIFY(indexedModel && !indexedModel->isEditable);

    const std::optional<PDFContentShadingModel> twoOutputs = readShading(axial(exponential({ 1, 0 }, { 0, 1 }, 1)));
    QVERIFY(twoOutputs && !twoOutputs->isEditable);
}

void ContentGroupsTest::readBoundAtDomainEnd()
{
    // ISO 32000-2, 7.10.4: a bound equal to Domain0 makes the first interval the one point Domain0 with the value of
    // the first function (here green), the second function has the rest (red -> blue). The color at the offset 0 -
    // the color beyond an extended start - is green, right behind it red: no stop of the model says that, so the
    // function is sampled and never taken for the two stops red and blue.
    const std::optional<PDFContentShadingModel> first = readShading(axial(stitching({ exponential({ 0, 1, 0 }, { 0, 1, 0 }, 1), exponential({ 1, 0, 0 }, { 0, 0, 1 }, 1) }, { 0 }, { 0, 1, 0, 1 })));
    QVERIFY(first && first->isEditable);
    QVERIFY(!first->isExact);
    QCOMPARE(first->stops.size(), size_t(16));
    QCOMPARE(stopsText({ first->stops[0] }), QByteArray("0:[0 1 0]^1"));

    // The same at Domain1: the last function has the one point 1
    const std::optional<PDFContentShadingModel> last = readShading(axial(stitching({ exponential({ 1, 0, 0 }, { 0, 0, 1 }, 1), exponential({ 0, 1, 0 }, { 0, 1, 0 }, 1) }, { 1 }, { 0, 1, 0, 1 })));
    QVERIFY(last && last->isEditable);
    QVERIFY(!last->isExact);
    QCOMPARE(last->stops.size(), size_t(16));
}

void ContentGroupsTest::readOutOfRange()
{
    // ISO 32000-2, 8.7.4.5.3: "If the value returned by the function for a given colour component is out of range,
    // it shall be adjusted to the nearest valid value". C1 [2 0 0] in DeviceRGB: red is min(1, 2 s) - a ramp to the
    // offset 0.5 and then constant, no piece from 0 to 2: sampled with the adjusted values (2 x 5/15 = 2/3 at the stop
    // 5, 2 x 8/15 adjusted to 1 at the stop 8).
    const std::optional<PDFContentShadingModel> model = readShading(axial(exponential({ 0, 0, 0 }, { 2, 0, 0 }, 1)));
    QVERIFY(model && model->isEditable);
    QVERIFY(!model->isExact);
    QCOMPARE(model->stops.size(), size_t(16));
    QVERIFY(std::abs(model->stops[5].color[0] - 2.0 / 3.0) < 1e-12);
    QCOMPARE(model->stops[8].color[0], 1.0);
    QCOMPARE(model->stops[15].color[0], 1.0);

    // A /Range of the function, which C1 leaves (7.10.3: the output is clipped to it): the same
    const PDFObject clipped = exponential({ 0 }, { 1 }, 1, { 0, 1 }, { { "Range", Documents::createNumberArrayObject({ 0, 0.5 }) } });
    const std::optional<PDFContentShadingModel> ranged = readShading(axial(clipped, "DeviceGray"));
    QVERIFY(ranged && ranged->isEditable);
    QVERIFY(!ranged->isExact);
    QVERIFY(std::abs(ranged->stops[5].color[0] - 1.0 / 3.0) < 1e-12);
    QCOMPARE(ranged->stops[15].color[0], 0.5);
}

void ContentGroupsTest::readFunctionWalk()
{
    // A function inside of itself (a stitching function, whose /Functions names it): the walk ends, the shading is
    // not editable
    const std::optional<PDFContentShadingModel> cycle = readShading([](PDFDocumentBuilder* builder)
    {
        const PDFObjectReference self = builder->addObject(PDFObject());
        builder->setObject(self, stitching({ PDFObject::createReference(self) }, { }, { 0, 1 }));
        return axial(PDFObject::createReference(self));
    });
    QVERIFY(cycle.has_value());
    QCOMPARE(cycle->shadingType, 2);
    QVERIFY(!cycle->isEditable);

    // One indirect function used by two pieces (a node of two paths) is no cycle: red -> blue twice, with a hard edge
    // at 0.5
    const std::optional<PDFContentShadingModel> shared = readShading([](PDFDocumentBuilder* builder)
    {
        const PDFObject piece = Documents::addObject(builder, exponential({ 1, 0, 0 }, { 0, 0, 1 }, 1));
        return axial(stitching({ piece, piece }, { 0.5 }, { 0, 1, 0, 1 }));
    });
    QVERIFY(shared && shared->isEditable && shared->isExact);
    QCOMPARE(stopsText(shared->stops), QByteArray("0:[1 0 0]^1 | 0.5:[0 0 1]^1 | 0.5:[1 0 0]^1 | 1:[0 0 1]^1"));

    // The depth: a stitching function of one stitching function of ... - 8 functions deep it is read (by its samples:
    // red -> blue, at the offset 1/3 red 2/3), 9 deep it is not
    for (const int depth : { 8, 9 })
    {
        const std::optional<PDFContentShadingModel> nested = readShading([depth](PDFDocumentBuilder* builder)
        {
            PDFObject function = Documents::addObject(builder, exponential({ 1, 0, 0 }, { 0, 0, 1 }, 1));
            for (int i = 1; i < depth; ++i)
            {
                function = Documents::addObject(builder, stitching({ function }, { }, { 0, 1 }));
            }
            return axial(function);
        });
        QVERIFY(nested.has_value());
        QCOMPARE(nested->isEditable, depth == 8);
        if (depth == 8)
        {
            QVERIFY(!nested->isExact);
            QVERIFY(std::abs(nested->stops[5].color[0] - 2.0 / 3.0) < 1e-12);
        }
    }

    // The number: five levels, each naming the next one eight times, are 1 + 8 + 64 + 512 + 4096 = 4681 functions
    // of five objects - more than the 4096 of one shading: not editable (and read at once: each object is walked once)
    const std::optional<PDFContentShadingModel> wide = readShading([](PDFDocumentBuilder* builder)
    {
        PDFObject function = Documents::addObject(builder, exponential({ 1, 0, 0 }, { 0, 0, 1 }, 1));
        for (int i = 0; i < 4; ++i)
        {
            function = Documents::addObject(builder, stitching(std::vector<PDFObject>(8, function), { 0.125, 0.25, 0.375, 0.5, 0.625, 0.75, 0.875 }, { 0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1 }));
        }
        return axial(function);
    });
    QVERIFY(wide.has_value());
    QVERIFY(!wide->isEditable);

    // Four such levels are 1 + 8 + 64 + 512 = 585 functions: read
    const std::optional<PDFContentShadingModel> narrow = readShading([](PDFDocumentBuilder* builder)
    {
        PDFObject function = Documents::addObject(builder, exponential({ 1, 0, 0 }, { 0, 0, 1 }, 1));
        for (int i = 0; i < 3; ++i)
        {
            function = Documents::addObject(builder, stitching(std::vector<PDFObject>(8, function), { 0.125, 0.25, 0.375, 0.5, 0.625, 0.75, 0.875 }, { 0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1 }));
        }
        return axial(function);
    });
    QVERIFY(narrow && narrow->isEditable);
}

void ContentGroupsTest::writeTwoStops()
{
    // << /ShadingType 2 /ColorSpace /DeviceRGB /Coords [0 0 100 0] /Domain [0 1] /Extend [true true] /Function <<
    // /FunctionType 2 /Domain [0 1] /C0 [1 0 0] /C1 [0 0 1] /N 1 >> >> (ISO 32000-2, 8.7.4.5.3, 7.10.3)
    ContentGroupsFixture fixture(shadingDocument("0 0 1 1 re f", axial(exponential({ 0 }, { 1 }, 1), "DeviceGray")));
    QVERIFY(fixture.page().isValid());

    PDFContentShadingModel model = axialModel({ { 0.0, { 1, 0, 0 }, 1.0 }, { 1.0, { 0, 0, 1 }, 1.0 } });
    QString errorText;
    QVERIFY2(PDFShadingWriter::check(&model, &errorText), qPrintable(errorText));
    const PDFObject shading = PDFShadingWriter::write(fixture.session(), model, PDFObject(), &errorText);
    QVERIFY2(shading.isDictionary(), qPrintable(errorText));

    QCOMPARE(keys(shading), QByteArrayList({ "ColorSpace", "Coords", "Domain", "Extend", "Function", "ShadingType" }));
    QCOMPARE(value(shading, "ShadingType"), PDFObject::createInteger(2));
    QCOMPARE(value(shading, "ColorSpace"), PDFObject::createName("DeviceRGB"));
    QCOMPARE(numbers(value(shading, "Coords")), Reals({ 0, 0, 100, 0 }));
    QCOMPARE(numbers(value(shading, "Domain")), Reals({ 0, 1 }));
    QCOMPARE(value(shading, "Extend"), Documents::createArrayObject({ PDFObject::createBool(true), PDFObject::createBool(true) }));

    const PDFObject function = value(shading, "Function");
    QCOMPARE(keys(function), QByteArrayList({ "C0", "C1", "Domain", "FunctionType", "N" }));
    QCOMPARE(value(function, "FunctionType"), PDFObject::createInteger(2));
    QCOMPARE(numbers(value(function, "Domain")), Reals({ 0, 1 }));
    QCOMPARE(numbers(value(function, "C0")), Reals({ 1, 0, 0 }));
    QCOMPARE(numbers(value(function, "C1")), Reals({ 0, 0, 1 }));
    QCOMPARE(value(function, "N"), PDFObject::createReal(1.0));

    // A radial shading: six coordinates, /Extend as the model says
    model.shadingType = 3;
    model.start = QPointF(10, 20);
    model.startRadius = 5;
    model.end = QPointF(30, 40);
    model.endRadius = 50;
    model.isExtendedAfter = false;
    QVERIFY2(PDFShadingWriter::check(&model, &errorText), qPrintable(errorText));
    const PDFObject radial = PDFShadingWriter::write(fixture.session(), model, PDFObject(), &errorText);
    QCOMPARE(value(radial, "ShadingType"), PDFObject::createInteger(3));
    QCOMPARE(numbers(value(radial, "Coords")), Reals({ 10, 20, 5, 30, 40, 50 }));
    QCOMPARE(value(radial, "Extend"), Documents::createArrayObject({ PDFObject::createBool(true), PDFObject::createBool(false) }));

    // A shading pattern around it: /Matrix only, when it is not the identity; /ExtGState of the old pattern kept
    const PDFObject plain = PDFShadingWriter::writePattern(shading, QTransform(), PDFObject());
    QCOMPARE(keys(plain), QByteArrayList({ "PatternType", "Shading", "Type" }));
    QCOMPARE(value(plain, "Type"), PDFObject::createName("Pattern"));
    QCOMPARE(value(plain, "PatternType"), PDFObject::createInteger(2));
    QCOMPARE(value(plain, "Shading"), shading);

    const PDFObject state = PDFObject::createReference(PDFObjectReference(77, 0));
    const PDFObject oldPattern = Documents::createDictionaryObject({ { "PatternType", PDFObject::createInteger(2) }, { "ExtGState", state }, { "Foo", PDFObject::createInteger(1) } });
    const PDFObject moved = PDFShadingWriter::writePattern(shading, QTransform(2, 0, 0, 3, 5, 6), oldPattern);
    QCOMPARE(keys(moved), QByteArrayList({ "ExtGState", "Matrix", "PatternType", "Shading", "Type" }));
    QCOMPARE(numbers(value(moved, "Matrix")), Reals({ 2, 0, 0, 3, 5, 6 }));
    QCOMPARE(value(moved, "ExtGState"), state);
}

void ContentGroupsTest::writeThreeStops()
{
    // A third stop (0.25, green): a stitching function of two pieces, /Bounds [0.25], /Encode [0 1 0 1] (ISO 32000-2,
    // 7.10.4: k - 1 bounds for k functions, 2 k numbers of /Encode); the exponent of a piece is the one of its first
    // stop
    ContentGroupsFixture fixture(shadingDocument("0 0 1 1 re f", axial(exponential({ 0 }, { 1 }, 1), "DeviceGray")));
    QVERIFY(fixture.page().isValid());

    PDFContentShadingModel model = axialModel({ { 0.0, { 1, 0, 0 }, 1.0 }, { 0.25, { 0, 1, 0 }, 2.0 }, { 1.0, { 0, 0, 1 }, 1.0 } });
    QString errorText;
    QVERIFY2(PDFShadingWriter::check(&model, &errorText), qPrintable(errorText));
    const PDFObject shading = PDFShadingWriter::write(fixture.session(), model, PDFObject(), &errorText);
    QVERIFY2(shading.isDictionary(), qPrintable(errorText));

    const PDFObject function = value(shading, "Function");
    QCOMPARE(keys(function), QByteArrayList({ "Bounds", "Domain", "Encode", "FunctionType", "Functions" }));
    QCOMPARE(value(function, "FunctionType"), PDFObject::createInteger(3));
    QCOMPARE(numbers(value(function, "Domain")), Reals({ 0, 1 }));
    QCOMPARE(numbers(value(function, "Bounds")), Reals({ 0.25 }));
    QCOMPARE(numbers(value(function, "Encode")), Reals({ 0, 1, 0, 1 }));

    const PDFObject functions = value(function, "Functions");
    QVERIFY(functions.isArray());
    QCOMPARE(functions.getArray()->getCount(), size_t(2));
    const PDFObject first = functions.getArray()->getItem(0);
    const PDFObject second = functions.getArray()->getItem(1);
    QCOMPARE(value(first, "FunctionType"), PDFObject::createInteger(2));
    QCOMPARE(numbers(value(first, "Domain")), Reals({ 0, 1 }));
    QCOMPARE(numbers(value(first, "C0")), Reals({ 1, 0, 0 }));
    QCOMPARE(numbers(value(first, "C1")), Reals({ 0, 1, 0 }));
    QCOMPARE(value(first, "N"), PDFObject::createReal(1.0));
    QCOMPARE(numbers(value(second, "C0")), Reals({ 0, 1, 0 }));
    QCOMPARE(numbers(value(second, "C1")), Reals({ 0, 0, 1 }));
    QCOMPARE(value(second, "N"), PDFObject::createReal(2.0));
}

void ContentGroupsTest::writeHardEdge()
{
    // The stops red, red at 0.4, blue at 0.4, blue: two pieces and ONE bound - the jump is the difference of C1 of
    // the first piece and C0 of the second one at the bound, no piece of the width 0 (ISO 32000-2, 7.10.4: the
    // bounds increase)
    ContentGroupsFixture fixture(shadingDocument("0 0 1 1 re f", axial(exponential({ 0 }, { 1 }, 1), "DeviceGray")));
    QVERIFY(fixture.page().isValid());

    PDFContentShadingModel model = axialModel({ { 0.0, { 1, 0, 0 }, 1.0 }, { 0.4, { 1, 0, 0 }, 1.0 }, { 0.4, { 0, 0, 1 }, 1.0 }, { 1.0, { 0, 0, 1 }, 1.0 } });
    QString errorText;
    QVERIFY2(PDFShadingWriter::check(&model, &errorText), qPrintable(errorText));
    const PDFObject function = value(PDFShadingWriter::write(fixture.session(), model, PDFObject(), &errorText), "Function");

    QCOMPARE(value(function, "FunctionType"), PDFObject::createInteger(3));
    QCOMPARE(numbers(value(function, "Bounds")), Reals({ 0.4 }));
    QCOMPARE(numbers(value(function, "Encode")), Reals({ 0, 1, 0, 1 }));
    const PDFObject functions = value(function, "Functions");
    QVERIFY(functions.isArray());
    QCOMPARE(functions.getArray()->getCount(), size_t(2));
    QCOMPARE(numbers(value(functions.getArray()->getItem(0), "C0")), Reals({ 1, 0, 0 }));
    QCOMPARE(numbers(value(functions.getArray()->getItem(0), "C1")), Reals({ 1, 0, 0 }));
    QCOMPARE(numbers(value(functions.getArray()->getItem(1), "C0")), Reals({ 0, 0, 1 }));
    QCOMPARE(numbers(value(functions.getArray()->getItem(1), "C1")), Reals({ 0, 0, 1 }));
}

void ContentGroupsTest::writeKeepsKeys()
{
    // The old dictionary has /BBox, /Background, /AntiAlias (ISO 32000-2, 8.7.4.3, the entries common to all
    // shadings), a sampled function and /Domain [2 4]: the three keys are kept as they are, the function and the
    // domain are the ones of the model
    const PDFObject box = Documents::createIntegerArrayObject({ 0, 0, 5, 5 });
    const PDFObject background = Documents::createIntegerArrayObject({ 1, 1, 1 });
    ContentGroupsFixture fixture(shadingDocument("0 0 1 1 re f", [&box, &background](PDFDocumentBuilder* builder)
    {
        const PDFObject function = Documents::addStreamObject(builder, { { "FunctionType", PDFObject::createInteger(0) },
                                                                         { "Domain", Documents::createIntegerArrayObject({ 2, 4 }) },
                                                                         { "Range", Documents::createIntegerArrayObject({ 0, 1, 0, 1, 0, 1 }) },
                                                                         { "Size", Documents::createIntegerArrayObject({ 2 }) },
                                                                         { "BitsPerSample", PDFObject::createInteger(8) } }, QByteArray("\x00\x00\x00\xFF\xFF\xFF", 6));
        return axial(function, "DeviceRGB", { { "BBox", box }, { "Background", background }, { "AntiAlias", PDFObject::createBool(true) },
                                               { "Domain", Documents::createIntegerArrayObject({ 2, 4 }) }, { "Foo", PDFObject::createInteger(1) } });
    }));
    const Key key = fixture.page();
    const PDFObject old = fixture.resource(key, Category::Shading, "Sh0");

    // The sampled function is read by its samples: black -> white, linear (two samples)
    const std::optional<PDFContentShadingModel> read = PDFShadingWriter::read(fixture.session(), old, nullptr);
    QVERIFY(read && read->isEditable);
    QVERIFY(!read->isExact);
    QVERIFY(std::abs(read->stops[5].color[1] - 1.0 / 3.0) < 1e-6);

    PDFContentShadingModel model = axialModel({ { 0.0, { 1, 0, 0 }, 1.0 }, { 1.0, { 0, 0, 1 }, 1.0 } });
    QString errorText;
    QVERIFY2(PDFShadingWriter::check(&model, &errorText), qPrintable(errorText));
    const PDFObject shading = PDFShadingWriter::write(fixture.session(), model, old, &errorText);
    QVERIFY2(shading.isDictionary(), qPrintable(errorText));

    QCOMPARE(keys(shading), QByteArrayList({ "AntiAlias", "BBox", "Background", "ColorSpace", "Coords", "Domain", "Extend", "Function", "ShadingType" }));
    QCOMPARE(value(shading, "BBox"), box);
    QCOMPARE(value(shading, "Background"), background);
    QCOMPARE(value(shading, "AntiAlias"), PDFObject::createBool(true));
    QCOMPARE(numbers(value(shading, "Domain")), Reals({ 0, 1 }));
    QCOMPARE(value(value(shading, "Function"), "FunctionType"), PDFObject::createInteger(2));
}

void ContentGroupsTest::writeSpaceByReference()
{
    // A color space of the document is used by reference: /ColorSpace is the object the model carries
    PDFObject space;
    ContentGroupsFixture fixture(shadingDocument("0 0 1 1 re f", [&space](PDFDocumentBuilder* builder)
    {
        const PDFObject profile = Documents::addStreamObject(builder, { { "N", PDFObject::createInteger(3) } }, QByteArray(132, '\0'));
        space = Documents::addObject(builder, Documents::createArrayObject({ PDFObject::createName("ICCBased"), profile }));
        return shadingObject(2, space, { 0, 0, 100, 0 }, exponential({ 1, 0, 0 }, { 0, 0, 1 }, 1));
    }));
    const Key key = fixture.page();
    QVERIFY(space.isReference());

    const std::optional<PDFContentShadingModel> read = PDFShadingWriter::read(fixture.session(), fixture.resource(key, Category::Shading, "Sh0"), nullptr);
    QVERIFY(read && read->isEditable && read->isExact);
    QCOMPARE(read->space.family, PDFContentColorFamily::ICCBased);
    QCOMPARE(read->space.object, space);

    PDFContentShadingModel model = *read;
    model.end = QPointF(50, 0);
    QString errorText;
    QVERIFY2(PDFShadingWriter::check(&model, &errorText), qPrintable(errorText));
    const PDFObject shading = PDFShadingWriter::write(fixture.session(), model, PDFObject(), &errorText);
    QVERIFY2(shading.isDictionary(), qPrintable(errorText));
    QCOMPARE(value(shading, "ColorSpace"), space);
    QCOMPARE(fixture.session()->getNextNewObjectNumber(), PDFInteger(1));
}

void ContentGroupsTest::writeBackgroundConverted()
{
    // The space changes from DeviceGray to DeviceRGB: /Background [0.5] becomes [0.5 0.5 0.5] (ISO 32000-2, 10.4.2:
    // gray to RGB is r = g = b = gray; the generic color management)
    ContentGroupsFixture fixture(shadingDocument("0 0 1 1 re f", axial(exponential({ 0 }, { 1 }, 1), "DeviceGray", { { "Background", Documents::createNumberArrayObject({ 0.5 }) } })));
    const Key key = fixture.page();
    const PDFObject old = fixture.resource(key, Category::Shading, "Sh0");

    PDFContentShadingModel model = axialModel({ { 0.0, { 0, 0, 0 }, 1.0 }, { 1.0, { 1, 1, 1 }, 1.0 } });
    QString errorText;
    QVERIFY2(PDFShadingWriter::check(&model, &errorText), qPrintable(errorText));
    const PDFObject shading = PDFShadingWriter::write(fixture.session(), model, old, &errorText);
    QVERIFY2(shading.isDictionary(), qPrintable(errorText));
    QCOMPARE(numbers(value(shading, "Background")), Reals({ 0.5, 0.5, 0.5 }));

    // The same space: the background is the object it was
    PDFContentShadingModel gray = model;
    gray.space = PDFContentColorSpace::createDevice(PDFContentColorFamily::DeviceGray);
    gray.stops = { { 0.0, { 0.25 }, 1.0 }, { 1.0, { 0.75 }, 1.0 } };
    QVERIFY2(PDFShadingWriter::check(&gray, &errorText), qPrintable(errorText));
    QCOMPARE(value(PDFShadingWriter::write(fixture.session(), gray, old, &errorText), "Background"), value(fixture.session()->getObject(old), "Background"));
}

void ContentGroupsTest::roundTrip()
{
    // read(write(model)) is the model: for the models of the rows above (two stops, three stops with an exponent,
    // a hard edge, a radial shading)
    ContentGroupsFixture fixture(shadingDocument("0 0 1 1 re f", axial(exponential({ 0 }, { 1 }, 1), "DeviceGray")));
    QVERIFY(fixture.page().isValid());

    std::vector<PDFContentShadingModel> models;
    models.push_back(axialModel({ { 0.0, { 1, 0, 0 }, 1.0 }, { 1.0, { 0, 0, 1 }, 1.0 } }));
    models.push_back(axialModel({ { 0.0, { 1, 0, 0 }, 2.5 }, { 1.0, { 0, 0, 1 }, 1.0 } }));
    models.push_back(axialModel({ { 0.0, { 1, 0, 0 }, 1.0 }, { 0.25, { 0, 1, 0 }, 2.0 }, { 1.0, { 0, 0, 1 }, 1.0 } }));
    models.push_back(axialModel({ { 0.0, { 1, 0, 0 }, 1.0 }, { 0.4, { 1, 0, 0 }, 1.0 }, { 0.4, { 0, 0, 1 }, 1.0 }, { 1.0, { 0, 0, 1 }, 1.0 } }));
    models.push_back(axialModel({ { 0.0, { 0.1, 0.2, 0.3 }, 1.0 }, { 0.3, { 0.4, 0.5, 0.6 }, 1.0 }, { 0.3, { 0.9, 0.8, 0.7 }, 3.0 }, { 0.7, { 0.6, 0.5, 0.4 }, 0.5 }, { 1.0, { 0, 0, 0 }, 1.0 } }));

    PDFContentShadingModel radial = axialModel({ { 0.0, { 1, 0, 0 }, 1.0 }, { 0.5, { 0, 1, 0 }, 1.0 }, { 1.0, { 0, 0, 1 }, 1.0 } });
    radial.shadingType = 3;
    radial.start = QPointF(10, 20);
    radial.startRadius = 0;
    radial.end = QPointF(30, 40);
    radial.endRadius = 50;
    radial.isExtendedBefore = false;
    models.push_back(radial);

    PDFContentShadingModel gray = axialModel({ { 0.0, { 0.25 }, 1.0 }, { 1.0, { 0.75 }, 1.0 } });
    gray.space = PDFContentColorSpace::createDevice(PDFContentColorFamily::DeviceGray);
    gray.isExtendedAfter = false;
    models.push_back(gray);

    for (size_t i = 0; i < models.size(); ++i)
    {
        PDFContentShadingModel model = models[i];
        QString errorText;
        QVERIFY2(PDFShadingWriter::check(&model, &errorText), qPrintable(errorText));
        const PDFObject shading = PDFShadingWriter::write(fixture.session(), model, PDFObject(), &errorText);
        QVERIFY2(shading.isDictionary(), qPrintable(errorText));

        const std::optional<PDFContentShadingModel> read = PDFShadingWriter::read(fixture.session(), shading, &errorText);
        QVERIFY2(read && read->isEditable && read->isExact, qPrintable(QString::number(i)));
        QVERIFY2(isSameModel(*read, model), qPrintable(QStringLiteral("%1: %2 instead of %3").arg(i).arg(QString::fromLatin1(stopsText(read->stops)), QString::fromLatin1(stopsText(model.stops)))));
    }
}

void ContentGroupsTest::roundTripRendered()
{
    // A shading read exactly and written again paints the same bitmap as the original: axial and radial, with and
    // without the extensions. The original has three pieces - red -> green with the exponent 2; (1 1 0) -> blue (a
    // piece encoded backward); (0 1 1) -> (1 0 1) - so the color jumps at both bounds: six stops.
    for (const bool isRadial : { false, true })
    {
        for (const bool isExtended : { false, true })
        {
            const PDFObject function = stitching({ exponential({ 1, 0, 0 }, { 0, 1, 0 }, 2), exponential({ 0, 0, 1 }, { 1, 1, 0 }, 1), exponential({ 0, 1, 1 }, { 1, 0, 1 }, 1) },
                                                 { 0.3, 0.6 }, { 0, 1, 1, 0, 0, 1 });
            const PDFObject extend = Documents::createArrayObject({ PDFObject::createBool(isExtended), PDFObject::createBool(isExtended) });
            const PDFObject original = isRadial ? shadingObject(3, PDFObject::createName("DeviceRGB"), { 90, 100, 10, 110, 100, 70 }, function, { { "Extend", extend } })
                                                : shadingObject(2, PDFObject::createName("DeviceRGB"), { 40, 20, 160, 60 }, function, { { "Extend", extend } });

            const QByteArray content = "/Pattern cs /P0 scn 0 0 200 200 re f";
            const PDFDocument before = shadingDocument(content, original);

            ContentGroupsFixture fixture(before);
            const Key key = fixture.page();
            QString errorText;
            std::optional<PDFContentShadingModel> model = PDFShadingWriter::read(fixture.session(), fixture.resource(key, Category::Shading, "Sh0"), &errorText);
            QVERIFY(model && model->isEditable && model->isExact);
            QCOMPARE(stopsText(model->stops), QByteArray("0:[1 0 0]^2 | 0.3:[0 1 0]^1 | 0.3:[1 1 0]^1 | 0.6:[0 0 1]^1 | 0.6:[0 1 1]^1 | 1:[1 0 1]^1"));
            QVERIFY2(PDFShadingWriter::check(&*model, &errorText), qPrintable(errorText));
            const PDFObject written = PDFShadingWriter::write(fixture.session(), *model, PDFObject(), &errorText);
            QVERIFY2(written.isDictionary(), qPrintable(errorText));
            QVERIFY(!(written == original));

            const QImage expected = renderPage(before);
            const QImage actual = renderPage(shadingDocument(content, written));
            QVERIFY2(paintedPixels(expected) > 1000, qPrintable(QString::number(paintedPixels(expected))));
            QVERIFY2(expected == actual, qPrintable(QStringLiteral("radial %1, extended %2").arg(isRadial).arg(isExtended)));
        }
    }
}

void ContentGroupsTest::checkRefusals()
{
    const std::vector<PDFContentShadingStop> twoStops = { { 0.0, { 1, 0, 0 }, 1.0 }, { 1.0, { 0, 0, 1 }, 1.0 } };
    const PDFContentShadingStop red = { 0.0, { 1, 0, 0 }, 1.0 };

    auto refusal = [](PDFContentShadingModel model)
    {
        QString errorText;
        return PDFShadingWriter::check(&model, &errorText) ? QStringLiteral("<accepted>") : errorText;
    };
    auto withOffsets = [&red](const Reals& offsets)
    {
        std::vector<PDFContentShadingStop> stops;
        for (const PDFReal offset : offsets)
        {
            PDFContentShadingStop stop = red;
            stop.offset = offset;
            stops.push_back(stop);
        }
        return axialModel(std::move(stops));
    };

    QCOMPARE(refusal(axialModel(twoStops)), QStringLiteral("<accepted>"));

    // The number of the stops
    QCOMPARE(refusal(axialModel({ red })), QStringLiteral("A shading needs at least two color stops."));
    QCOMPARE(PDFShadingWriter::MAXIMUM_STOPS, size_t(256));
    Reals many(PDFShadingWriter::MAXIMUM_STOPS + 1);
    for (size_t i = 0; i < many.size(); ++i)
    {
        many[i] = PDFReal(i) / PDFReal(many.size() - 1);
    }
    QCOMPARE(refusal(withOffsets(many)), QStringLiteral("A shading cannot have more than 256 color stops."));
    many.pop_back();
    many.back() = 1.0;
    QCOMPARE(refusal(withOffsets(many)), QStringLiteral("<accepted>"));

    // The order of the stops: descending offsets, three at one offset, two at 0, two at 1, a first one above 0, a
    // last one below 1
    const QString notInOrder = QStringLiteral("The color stops of a shading are not in order.");
    QCOMPARE(refusal(withOffsets({ 0, 0.6, 0.4, 1 })), notInOrder);
    QCOMPARE(refusal(withOffsets({ 0, 0.5, 0.5, 0.5, 1 })), notInOrder);
    QCOMPARE(refusal(withOffsets({ 0, 0, 1 })), notInOrder);
    QCOMPARE(refusal(withOffsets({ 0, 1, 1 })), notInOrder);
    QCOMPARE(refusal(withOffsets({ 0.1, 1 })), notInOrder);
    QCOMPARE(refusal(withOffsets({ 0, 0.9 })), notInOrder);
    QCOMPARE(refusal(withOffsets({ 0, 0.5, 0.5, 1 })), QStringLiteral("<accepted>"));

    // The geometry (ISO 32000-2, 8.7.4.5.3: coincident end points paint nothing; 8.7.4.5.4: the radii are not
    // negative, and two radii 0 paint nothing)
    PDFContentShadingModel samePoints = axialModel(twoStops);
    samePoints.end = samePoints.start;
    QCOMPARE(refusal(samePoints), QStringLiteral("The start and the end of an axial shading are the same point."));

    PDFContentShadingModel radial = axialModel(twoStops);
    radial.shadingType = 3;
    radial.startRadius = 0;
    radial.endRadius = 10;
    QCOMPARE(refusal(radial), QStringLiteral("<accepted>"));
    radial.startRadius = -1;
    QCOMPARE(refusal(radial), QStringLiteral("The radius of a radial shading cannot be negative."));
    radial.startRadius = 0;
    radial.endRadius = 0;
    QCOMPARE(refusal(radial), QStringLiteral("Both radii of a radial shading are zero."));
    radial.end = radial.start;
    QCOMPARE(refusal(radial), QStringLiteral("Both circles of a radial shading are the same point."));
    radial.endRadius = 10;
    QCOMPARE(refusal(radial), QStringLiteral("<accepted>"));

    // The numbers
    const QString notNumber = QStringLiteral("A value of the shading is not a number.");
    PDFContentShadingModel infinite = axialModel(twoStops);
    infinite.end.setX(std::numeric_limits<PDFReal>::quiet_NaN());
    QCOMPARE(refusal(infinite), notNumber);
    PDFContentShadingModel zeroExponent = axialModel(twoStops);
    zeroExponent.stops[0].exponent = 0.0;
    QCOMPARE(refusal(zeroExponent), notNumber);
    PDFContentShadingModel infiniteOffset = axialModel({ red, { std::numeric_limits<PDFReal>::infinity(), { 0, 0, 1 }, 1.0 } });
    QCOMPARE(refusal(infiniteOffset), notNumber);

    // The space: Pattern and Indexed (ISO 32000-2, 8.7.4.3, 8.7.4.4), a space, which is none
    const QString noSpace = QStringLiteral("A shading cannot use this color space.");
    PDFContentShadingModel pattern = axialModel(twoStops);
    pattern.space = PDFContentColorSpace();
    pattern.space.family = PDFContentColorFamily::Pattern;
    QCOMPARE(refusal(pattern), noSpace);
    PDFContentShadingModel indexed = axialModel({ { 0.0, { 0 }, 1.0 }, { 1.0, { 1 }, 1.0 } });
    indexed.space = PDFContentColorSpace();
    indexed.space.family = PDFContentColorFamily::Indexed;
    indexed.space.components.resize(1);
    QCOMPARE(refusal(indexed), noSpace);
    PDFContentShadingModel none = axialModel(twoStops);
    none.space = PDFContentColorSpace();
    QCOMPARE(refusal(none), noSpace);

    // A model of another type
    PDFContentShadingModel mesh = axialModel(twoStops);
    mesh.shadingType = 4;
    QCOMPARE(refusal(mesh), QStringLiteral("Only axial and radial shadings can be edited."));

    // The colors: the number of the components is checked (the text of PDFContentColorSpaces::check); a component
    // out of its range is adjusted, not refused; the exponents nothing uses become 1
    PDFContentShadingModel twoComponents = axialModel({ { 0.0, { 1, 0 }, 1.0 }, { 1.0, { 0, 0, 1 }, 1.0 } });
    const QString componentsText = refusal(twoComponents);
    QVERIFY2(componentsText.contains(QStringLiteral("3")) && componentsText.contains(QStringLiteral("2")) && componentsText != QStringLiteral("<accepted>"), qPrintable(componentsText));

    PDFContentShadingModel clamped = axialModel({ { 0.0, { 1.5, -0.2, 0.5 }, 7.0 }, { 0.5, { 0, 1, 0 }, 9.0 }, { 0.5, { 0, 0, 1 }, 3.0 }, { 1.0, { 0, 0, 1 }, 5.0 } });
    QString errorText;
    QVERIFY2(PDFShadingWriter::check(&clamped, &errorText), qPrintable(errorText));
    QCOMPARE(stopsText(clamped.stops), QByteArray("0:[1 0 0.5]^7 | 0.5:[0 1 0]^1 | 0.5:[0 0 1]^3 | 1:[0 0 1]^1"));
}

void ContentGroupsTest::handlesPattern()
{
    // ISO 32000-2, 8.7.3.1: the pattern matrix maps the pattern space to the default space of the content, in which
    // the pattern is a resource - the current transformation matrix of the painted object does not act on it. The
    // content is rotated by 90 degrees; /P0 has /Matrix [1 0 0 1 50 60] and /Coords [0 0 100 0]: the end points are
    // (0, 0) + (50, 60) = (50, 60) and (100, 0) + (50, 60) = (150, 60).
    ContentGroupsFixture fixture(shadingDocument("0 1 -1 0 300 0 cm /Pattern cs /P0 scn 0 0 100 50 re f /Pattern CS /P0 SCN 0 0 5 5 re S 1 0 0 rg 0 0 1 1 re f",
                                                 axial(exponential({ 1, 0, 0 }, { 0, 0, 1 }, 1)), { 1, 0, 0, 1, 50, 60 }));
    const Key key = fixture.page();
    const PDFContentNodeReference path = fixture.node(key, Kind::Path, 0);
    const PDFContentNodeReference stroked = fixture.node(key, Kind::Path, 1);
    const PDFContentNodeReference plain = fixture.node(key, Kind::Path, 2);
    QVERIFY(path.isValid() && stroked.isValid() && plain.isValid());

    const std::optional<QTransform> matrix = PDFShadingWriter::getShadingToContainerMatrix(fixture.session(), key, path.node, false);
    QVERIFY(matrix.has_value());
    QCOMPARE(matrix->map(QPointF(0, 0)), QPointF(50, 60));
    QCOMPARE(matrix->map(QPointF(100, 0)), QPointF(150, 60));

    // The stroke of the second path has the pattern too; the third path is filled with a plain color (its stroke
    // color is still the pattern of the state)
    QVERIFY(PDFShadingWriter::getShadingToContainerMatrix(fixture.session(), key, stroked.node, true).has_value());
    QVERIFY(!PDFShadingWriter::getShadingToContainerMatrix(fixture.session(), key, plain.node, false).has_value());

    // A node, which is none, and a node without a shading
    QVERIFY(!PDFShadingWriter::getShadingToContainerMatrix(fixture.session(), key, PDFContentNodeId{ 999999 }, false).has_value());
    QVERIFY(!PDFShadingWriter::getShadingToContainerMatrix(fixture.session(), key, fixture.session()->getContainer(key)->getRoot()->getId(), false).has_value());

    // A pattern without /Matrix: the identity
    ContentGroupsFixture identity(shadingDocument("2 0 0 2 0 0 cm /Pattern cs /P0 scn 0 0 100 50 re f", axial(exponential({ 1, 0, 0 }, { 0, 0, 1 }, 1))));
    const Key identityKey = identity.page();
    const std::optional<QTransform> identityMatrix = PDFShadingWriter::getShadingToContainerMatrix(identity.session(), identityKey, identity.node(identityKey, Kind::Path).node, false);
    QVERIFY(identityMatrix.has_value());
    QCOMPARE(identityMatrix->map(QPointF(100, 0)), QPointF(100, 0));
}

void ContentGroupsTest::handlesOperator()
{
    // ISO 32000-2, 8.7.4.2: the operator sh paints the shading in the current user space. "1 0 0 1 20 30 cm /Sh0 sh"
    // with /Coords [0 0 100 0]: (20, 30) and (120, 30).
    ContentGroupsFixture fixture(shadingDocument("1 0 0 1 20 30 cm /Sh0 sh", axial(exponential({ 1, 0, 0 }, { 0, 0, 1 }, 1))));
    const Key key = fixture.page();
    const PDFContentNodeReference node = fixture.node(key, Kind::Shading);
    QVERIFY(node.isValid());

    std::optional<QTransform> matrix = PDFShadingWriter::getShadingToContainerMatrix(fixture.session(), key, node.node, false);
    QVERIFY(matrix.has_value());
    QCOMPARE(matrix->map(QPointF(0, 0)), QPointF(20, 30));
    QCOMPARE(matrix->map(QPointF(100, 0)), QPointF(120, 30));

    // The node moved by (5, 5): the handles follow its override
    QString errorText;
    QVERIFY2(fixture.execute(Factory::createTransform({ node }, QTransform::fromTranslate(5, 5)), &errorText), qPrintable(errorText));
    matrix = PDFShadingWriter::getShadingToContainerMatrix(fixture.session(), key, node.node, true);
    QVERIFY(matrix.has_value());
    QCOMPARE(matrix->map(QPointF(0, 0)), QPointF(25, 35));
    QCOMPARE(matrix->map(QPointF(100, 0)), QPointF(125, 35));
}

void ContentGroupsTest::newAxial()
{
    // A path with the box (100, 50) - (150, 70) filled with "1 0 0 rg": the unit square of the pattern space is the
    // box - /Matrix [50 0 0 20 100 50] -, the axis runs from its left edge to its right edge - /Coords [0 0 1 0] -,
    // extended at both ends, from the fill color to white (1 1 1 in DeviceRGB)
    ContentGroupsFixture fixture(patternDocument("1 0 0 rg 100 50 50 20 re f", { }));
    const Key key = fixture.page();
    const PDFContentNodeReference path = fixture.node(key, Kind::Path);

    const PDFInteger objectNumberBefore = fixture.session()->getNextNewObjectNumber();
    const PDFContentCommandPointer command = PDFContentGroupCommands::createSetNewShadingFill({ path }, false, PDFContentGroupCommands::NewShading::Axial);
    QVERIFY(command != nullptr);
    QCOMPARE(command->getText(), QStringLiteral("Set Pattern Fill"));
    QString errorText;
    QVERIFY2(fixture.execute(command, &errorText), qPrintable(errorText));

    // One new object of the session: the pattern, named by the override of the path
    QCOMPARE(fixture.session()->getNextNewObjectNumber(), objectNumberBefore + 1);
    QCOMPARE(command->getNewObjects().size(), size_t(1));
    const PDFObject pattern = overridePattern(fixture, path);
    QCOMPARE(keys(pattern), QByteArrayList({ "Matrix", "PatternType", "Shading", "Type" }));
    QCOMPARE(numbers(value(pattern, "Matrix")), Reals({ 50, 0, 0, 20, 100, 50 }));

    const PDFObject shading = value(pattern, "Shading");
    QCOMPARE(value(shading, "ShadingType"), PDFObject::createInteger(2));
    QCOMPARE(value(shading, "ColorSpace"), PDFObject::createName("DeviceRGB"));
    QCOMPARE(numbers(value(shading, "Coords")), Reals({ 0, 0, 1, 0 }));
    QCOMPARE(value(shading, "Extend"), Documents::createArrayObject({ PDFObject::createBool(true), PDFObject::createBool(true) }));
    QCOMPARE(numbers(value(value(shading, "Function"), "C0")), Reals({ 1, 0, 0 }));
    QCOMPARE(numbers(value(value(shading, "Function"), "C1")), Reals({ 1, 1, 1 }));

    // The content: the pattern by its name in a wrap of the path (ISO 32000-2, 8.7.3.2)
    QCOMPARE(fixture.written(key), QByteArray("1 0 0 rg q /Pattern cs /P1 scn 100 50 50 20 re f Q"));

    // The handles of the new shading: the left and the right edge of the box at its bottom
    const std::optional<QTransform> matrix = PDFShadingWriter::getShadingToContainerMatrix(fixture.session(), key, path.node, false);
    QVERIFY(matrix.has_value());
    QCOMPARE(matrix->map(QPointF(0, 0)), QPointF(100, 50));
    QCOMPARE(matrix->map(QPointF(1, 0)), QPointF(150, 50));

    // Undo: the path has its color again
    QVERIFY(fixture.session()->undo().has_value());
    QCOMPARE(fixture.written(key), QByteArray("1 0 0 rg 100 50 50 20 re f"));
}

void ContentGroupsTest::newRadial()
{
    // The same path: from the center of the box to the ellipse inscribed in it - /Coords [0.5 0.5 0 0.5 0.5 0.5] of
    // the unit square
    ContentGroupsFixture fixture(patternDocument("1 0 0 rg 100 50 50 20 re f", { }));
    const Key key = fixture.page();
    const PDFContentNodeReference path = fixture.node(key, Kind::Path);

    QString errorText;
    QVERIFY2(fixture.execute(PDFContentGroupCommands::createSetNewShadingFill({ path }, false, PDFContentGroupCommands::NewShading::Radial), &errorText), qPrintable(errorText));
    const PDFObject pattern = overridePattern(fixture, path);
    QCOMPARE(numbers(value(pattern, "Matrix")), Reals({ 50, 0, 0, 20, 100, 50 }));
    const PDFObject shading = value(pattern, "Shading");
    QCOMPARE(value(shading, "ShadingType"), PDFObject::createInteger(3));
    QCOMPARE(numbers(value(shading, "Coords")), Reals({ 0.5, 0.5, 0, 0.5, 0.5, 0.5 }));
    QCOMPARE(value(shading, "Extend"), Documents::createArrayObject({ PDFObject::createBool(true), PDFObject::createBool(true) }));
    QCOMPARE(numbers(value(value(shading, "Function"), "C0")), Reals({ 1, 0, 0 }));
    QCOMPARE(numbers(value(value(shading, "Function"), "C1")), Reals({ 1, 1, 1 }));
}

void ContentGroupsTest::newWhitePerSpace()
{
    using Family = PDFContentColorFamily;

    // A space of a family with n components of the range 0 ... 1 (made by hand: createNew reads only the family and
    // the components)
    auto space = [](Family family, size_t count, PDFReal minimum = 0.0, PDFReal maximum = 1.0)
    {
        PDFContentColorSpace result;
        result.family = family;
        result.object = PDFObject::createReference(PDFObjectReference(50, 0));
        result.components.resize(count);
        for (PDFContentColorComponentInfo& info : result.components)
        {
            info.minimum = minimum;
            info.maximum = maximum;
        }
        return result;
    };
    auto create = [](const std::optional<PDFContentColor>& color)
    {
        QTransform matrix;
        return PDFShadingWriter::createNew(false, QRectF(0, 0, 10, 10), color, &matrix);
    };

    // White: no ink in DeviceCMYK and for the colorants of a Separation and a DeviceN, L* 100 in Lab, 1 for the
    // additive spaces; an ICCBased space by the number of its components
    const PDFContentShadingModel cmyk = create(PDFContentColor{ PDFContentColorSpace::createDevice(Family::DeviceCMYK), { 0.1, 0.2, 0.3, 0.4 } });
    QCOMPARE(cmyk.space.family, Family::DeviceCMYK);
    QCOMPARE(stopsText(cmyk.stops), QByteArray("0:[0.1 0.2 0.3 0.4]^1 | 1:[0 0 0 0]^1"));

    const PDFContentShadingModel gray = create(PDFContentColor{ PDFContentColorSpace::createDevice(Family::DeviceGray), { 0.3 } });
    QCOMPARE(stopsText(gray.stops), QByteArray("0:[0.3]^1 | 1:[1]^1"));

    const PDFContentShadingModel separation = create(PDFContentColor{ space(Family::Separation, 1), { 0.8 } });
    QCOMPARE(separation.space.family, Family::Separation);
    QCOMPARE(stopsText(separation.stops), QByteArray("0:[0.8]^1 | 1:[0]^1"));

    const PDFContentShadingModel deviceN = create(PDFContentColor{ space(Family::DeviceN, 2), { 0.8, 0.6 } });
    QCOMPARE(stopsText(deviceN.stops), QByteArray("0:[0.8 0.6]^1 | 1:[0 0]^1"));

    const PDFContentShadingModel lab = create(PDFContentColor{ space(Family::Lab, 3, -100.0, 100.0), { 50, 10, -10 } });
    QCOMPARE(lab.space.family, Family::Lab);
    QCOMPARE(stopsText(lab.stops), QByteArray("0:[50 10 -10]^1 | 1:[100 0 0]^1"));

    const PDFContentShadingModel calRgb = create(PDFContentColor{ space(Family::CalRGB, 3), { 0.1, 0.2, 0.3 } });
    QCOMPARE(stopsText(calRgb.stops), QByteArray("0:[0.1 0.2 0.3]^1 | 1:[1 1 1]^1"));

    const PDFContentShadingModel icc3 = create(PDFContentColor{ space(Family::ICCBased, 3), { 0.1, 0.2, 0.3 } });
    QCOMPARE(icc3.space.family, Family::ICCBased);
    QCOMPARE(stopsText(icc3.stops), QByteArray("0:[0.1 0.2 0.3]^1 | 1:[1 1 1]^1"));
    const PDFContentShadingModel icc4 = create(PDFContentColor{ space(Family::ICCBased, 4), { 0.1, 0.2, 0.3, 0.4 } });
    QCOMPARE(stopsText(icc4.stops), QByteArray("0:[0.1 0.2 0.3 0.4]^1 | 1:[0 0 0 0]^1"));

    // No color, which can be used - none at all, an Indexed space, an ICCBased space with other ranges: DeviceRGB
    // from black to white
    for (const std::optional<PDFContentColor>& color : { std::optional<PDFContentColor>(), std::optional<PDFContentColor>(PDFContentColor{ space(Family::Indexed, 1, 0.0, 255.0), { 3 } }),
                                                         std::optional<PDFContentColor>(PDFContentColor{ space(Family::ICCBased, 3, -1.0, 1.0), { 0.1, 0.2, 0.3 } }) })
    {
        const PDFContentShadingModel model = create(color);
        QCOMPARE(model.space.family, Family::DeviceRGB);
        QVERIFY(model.space.isDevice());
        QCOMPARE(stopsText(model.stops), QByteArray("0:[0 0 0]^1 | 1:[1 1 1]^1"));
    }
    QVERIFY(PDFShadingWriter::isSpaceOfNewShading(space(Family::ICCBased, 3)));
    QVERIFY(!PDFShadingWriter::isSpaceOfNewShading(space(Family::ICCBased, 3, -1.0, 1.0)));
    QVERIFY(!PDFShadingWriter::isSpaceOfNewShading(space(Family::Indexed, 1)));
    QVERIFY(!PDFShadingWriter::isSpaceOfNewShading(space(Family::Pattern, 0)));

    // By the command: a path filled in DeviceCMYK gets a shading of that space; a path filled with a pattern gets
    // DeviceRGB with a black first stop
    ContentGroupsFixture fixture(patternDocument("0.1 0.2 0.3 0.4 k 0 0 10 10 re f /Pattern cs /P0 scn 20 0 10 10 re f", { Pattern::Colored }));
    const Key key = fixture.page();
    const PDFContentNodeReference inked = fixture.node(key, Kind::Path, 0);
    const PDFContentNodeReference patterned = fixture.node(key, Kind::Path, 1);
    QString errorText;
    QVERIFY2(fixture.execute(PDFContentGroupCommands::createSetNewShadingFill({ inked, patterned }, false, PDFContentGroupCommands::NewShading::Axial), &errorText), qPrintable(errorText));

    const PDFObject inkedShading = value(overridePattern(fixture, inked), "Shading");
    QCOMPARE(value(inkedShading, "ColorSpace"), PDFObject::createName("DeviceCMYK"));
    const Reals first = numbers(value(value(inkedShading, "Function"), "C0"));
    QCOMPARE(first.size(), size_t(4));
    for (size_t i = 0; i < 4; ++i)
    {
        // The color of the content is read from the state of the renderer (float)
        QVERIFY(std::abs(first[i] - 0.1 * PDFReal(i + 1)) < 1e-6);
    }
    QCOMPARE(numbers(value(value(inkedShading, "Function"), "C1")), Reals({ 0, 0, 0, 0 }));

    const PDFObject patternedShading = value(overridePattern(fixture, patterned), "Shading");
    QCOMPARE(value(patternedShading, "ColorSpace"), PDFObject::createName("DeviceRGB"));
    QCOMPARE(numbers(value(value(patternedShading, "Function"), "C0")), Reals({ 0, 0, 0 }));
    QCOMPARE(numbers(value(value(patternedShading, "Function"), "C1")), Reals({ 1, 1, 1 }));
}

void ContentGroupsTest::newDegenerateBox()
{
    // A horizontal line from (100, 50) to (150, 50): its box has the height 0, which is taken as 1 - /Matrix [50 0 0 1
    // 100 50]
    QTransform matrix;
    PDFShadingWriter::createNew(false, QRectF(100, 50, 50, 0), std::nullopt, &matrix);
    QCOMPARE(matrix, QTransform(50, 0, 0, 1, 100, 50));
    PDFShadingWriter::createNew(true, QRectF(100, 50, 0, 20), std::nullopt, &matrix);
    QCOMPARE(matrix, QTransform(1, 0, 0, 20, 100, 50));

    // By the command, as the stroke of the line: a stroke pattern (ISO 32000-2, 8.7.3.2: CS, SCN), no fill switched on
    ContentGroupsFixture fixture(patternDocument("100 50 m 150 50 l S", { }));
    const Key key = fixture.page();
    const PDFContentNodeReference line = fixture.node(key, Kind::Path);
    QString errorText;
    const PDFContentCommandPointer command = PDFContentGroupCommands::createSetNewShadingFill({ line }, true, PDFContentGroupCommands::NewShading::Axial);
    QCOMPARE(command->getText(), QStringLiteral("Set Pattern Stroke"));
    QVERIFY2(fixture.execute(command, &errorText), qPrintable(errorText));
    QCOMPARE(numbers(value(overridePattern(fixture, line, true), "Matrix")), Reals({ 50, 0, 0, 1, 100, 50 }));
    QCOMPARE(fixture.written(key), QByteArray("q /Pattern CS /P1 SCN 100 50 m 150 50 l S Q"));
}

void ContentGroupsTest::patternNewAxial()
{
    // "new": "axial" of set_pattern_fill: one new shading per node, each from its own box and its own fill color
    const QByteArray content = "1 0 0 rg 0 0 10 10 re f 0 1 0 rg 20 30 40 50 re S";
    ContentGroupsFixture fixture(patternDocument(content, { }));
    const Key key = fixture.page();
    const PDFContentNodeReference first = fixture.node(key, Kind::Path, 0);
    const PDFContentNodeReference second = fixture.node(key, Kind::Path, 1);

    const PDFContentCommandPointer command = PDFContentGroupCommands::createSetNewShadingFill({ first, second }, false, PDFContentGroupCommands::NewShading::Axial);
    QString errorText;
    QVERIFY2(fixture.execute(command, &errorText), qPrintable(errorText));
    QCOMPARE(command->getNewObjects().size(), size_t(2));

    const PDFObject firstPattern = overridePattern(fixture, first);
    const PDFObject secondPattern = overridePattern(fixture, second);
    QCOMPARE(numbers(value(firstPattern, "Matrix")), Reals({ 10, 0, 0, 10, 0, 0 }));
    QCOMPARE(numbers(value(secondPattern, "Matrix")), Reals({ 40, 0, 0, 50, 20, 30 }));
    QCOMPARE(numbers(value(value(value(firstPattern, "Shading"), "Function"), "C0")), Reals({ 1, 0, 0 }));
    QCOMPARE(numbers(value(value(value(secondPattern, "Shading"), "Function"), "C0")), Reals({ 0, 1, 0 }));

    // The second path was only stroked: a fill pattern switches its fill on (contract 11)
    const QByteArray applied = "1 0 0 rg q /Pattern cs /P1 scn 0 0 10 10 re f Q 0 1 0 rg q /Pattern cs /P2 scn 20 30 40 50 re B Q";
    QCOMPARE(fixture.written(key), applied);

    // The script
    const QJsonObject json = command->toJson();
    QCOMPARE(json.value("type").toString(), QStringLiteral("set_pattern_fill"));
    QCOMPARE(json.value("new").toString(), QStringLiteral("axial"));
    QCOMPARE(json.value("stroke").toBool(true), false);
    QCOMPARE(json.value("ids").toArray().size(), 2);
    QVERIFY(!json.contains("pattern") && !json.contains("base"));
    QCOMPARE(PDFContentGroupCommands::createSetNewShadingFill({ first }, true, PDFContentGroupCommands::NewShading::Radial)->toJson().value("new").toString(), QStringLiteral("radial"));

    ContentGroupsFixture replay(patternDocument(content, { }));
    const Key replayKey = replay.page();
    std::vector<QString> errors;
    const PDFContentCommandPointer read = Factory::fromJson(json, replay.session(), QStringLiteral("operations.items[0]"), &errors);
    QVERIFY2(read && errors.empty(), errors.empty() ? "no command" : qPrintable(errors.front()));
    QVERIFY2(replay.execute(read, &errorText), qPrintable(errorText));
    QCOMPARE(replay.written(replayKey), applied);
    QCOMPARE(overridePattern(replay, replay.node(replayKey, Kind::Path, 1)), secondPattern);
    QCOMPARE(read->toJson(), json);

    // An image alone takes no shading: refused as unchanged; inside of the cell of an uncolored pattern (ISO 32000-2,
    // 8.7.3.3) nothing takes one
    ContentGroupsFixture images(patternDocument("/Im1 Do", { }));
    const Key imagesKey = images.page();
    const PDFContentCommandPointer image = PDFContentGroupCommands::createSetNewShadingFill({ images.node(imagesKey, Kind::Image) }, false, PDFContentGroupCommands::NewShading::Axial);
    QVERIFY(!images.execute(image, &errorText));
    QVERIFY(image->isRefusedAsUnchanged());

    // The page of Documents::createTwoTilingPatternsDocument paints with the uncolored pattern /PU
    ContentGroupsFixture cells(Documents::createTwoTilingPatternsDocument());
    const Key cellsKey = cells.page();
    const Key cell = Key::createPatternCell(cells.pattern(cellsKey, "PU"));
    QVERIFY(cells.loadContainer(cell));
    QVERIFY(cells.session()->getContainer(cell)->isColorIgnored());
    QVERIFY(!cells.execute(PDFContentGroupCommands::createSetNewShadingFill({ cells.node(cell, Kind::Path) }, false, PDFContentGroupCommands::NewShading::Axial), &errorText));
    QCOMPARE(errorText, QStringLiteral("A pattern cannot be used inside of the cell of an uncolored pattern."));
    QVERIFY(cells.session()->getContainer(cell)->isUnchanged());
}

// -------------------------------------------------------------------------------------------------
//  Contract 10 (command): EditShading
// -------------------------------------------------------------------------------------------------

void ContentGroupsTest::editPatternNewObject()
{
    // Two paths filled with the same shading pattern /P0 (/Matrix [1 0 0 1 5 6], /Coords [0 0 100 0]); the end point
    // of the shading of the first one is moved to (60, 0)
    const QByteArray content = "/Pattern cs /P0 scn 0 0 10 10 re f 20 0 10 10 re f";
    ContentGroupsFixture fixture(shadingDocument(content, axial(exponential({ 1, 0, 0 }, { 0, 0, 1 }, 1)), { 1, 0, 0, 1, 5, 6 }));
    const Key key = fixture.page();
    const PDFContentNodeReference first = fixture.node(key, Kind::Path, 0);
    const PDFContentNodeReference second = fixture.node(key, Kind::Path, 1);
    const PDFObjectReference original = fixture.pattern(key, "P0");
    QVERIFY(first.isValid() && second.isValid() && original.isValid());
    const PDFObject originalBefore = fixture.session()->getObjectByReference(original);

    std::optional<PDFContentShadingModel> model = PDFShadingWriter::read(fixture.session(), value(originalBefore, "Shading"), nullptr);
    QVERIFY(model && model->isEditable);
    model->end = QPointF(60, 0);

    const PDFInteger objectNumberBefore = fixture.session()->getNextNewObjectNumber();
    const PDFContentCommandPointer command = PDFContentGroupCommands::createEditShading(first, false, *model);
    QVERIFY(command != nullptr);
    QCOMPARE(command->getType(), QByteArray("edit_shading"));
    QCOMPARE(command->getText(), QStringLiteral("Edit Shading"));
    QString errorText;
    QVERIFY2(fixture.execute(command, &errorText), qPrintable(errorText));

    // The first path names ONE new object of the session: a pattern with the new /Coords and the old /Matrix
    QCOMPARE(fixture.session()->getNextNewObjectNumber(), objectNumberBefore + 1);
    const std::optional<PDFContentColorValue> color = fixture.overrideColor(first);
    QVERIFY(color && color->patternObject.isReference());
    const PDFObjectReference created = color->patternObject.getReference();
    QCOMPARE(created, PDFObjectReference(objectNumberBefore, PDFContentEditSession::NEW_OBJECT_GENERATION));
    QVERIFY(color->colorSpaceObject.isNull() && color->components.empty() && color->deviceSpace.isEmpty());
    QCOMPARE(command->getNewObjects(), std::vector<PDFObjectReference>({ created }));

    const PDFObject pattern = fixture.session()->getObject(color->patternObject);
    QCOMPARE(keys(pattern), QByteArrayList({ "Matrix", "PatternType", "Shading", "Type" }));
    QCOMPARE(numbers(value(pattern, "Matrix")), Reals({ 1, 0, 0, 1, 5, 6 }));
    QCOMPARE(numbers(value(value(pattern, "Shading"), "Coords")), Reals({ 0, 0, 60, 0 }));
    QCOMPARE(numbers(value(value(value(pattern, "Shading"), "Function"), "C0")), Reals({ 1, 0, 0 }));
    QCOMPARE(numbers(value(value(value(pattern, "Shading"), "Function"), "C1")), Reals({ 0, 0, 1 }));

    // The second path and the object of the document are what they were
    QVERIFY(!fixture.overrideColor(second).has_value());
    QCOMPARE(fixture.session()->getObjectByReference(original), originalBefore);
    QVERIFY(fixture.session()->getReplacedObject(original).isNull());
    QCOMPARE(numbers(value(value(fixture.session()->getObjectByReference(original), "Shading"), "Coords")), Reals({ 0, 0, 100, 0 }));

    // The content: the first path in a wrap with the new pattern, the second one as it was
    QCOMPARE(fixture.written(key), QByteArray("/Pattern cs /P0 scn q /Pattern cs /P1 scn 0 0 10 10 re f Q 20 0 10 10 re f"));
    const PDFContentResources resources = fixture.resources(key);
    QCOMPARE(count(resources, Category::Pattern), size_t(2));
    QCOMPARE(resources.getObject(Category::Pattern, "P0"), PDFObject::createReference(original));
    QCOMPARE(resources.getObject(Category::Pattern, "P1"), PDFObject::createReference(created));

    // The written document has both patterns
    PDFContentWriteResult writeResult;
    const PDFDocumentPointer written = fixture.writePagePreview(&writeResult);
    QVERIFY(written);
    const PDFDictionary* pageResources = written->getDictionaryFromObject(written->getCatalog()->getPage(0)->getResources());
    const PDFDictionary* patterns = pageResources ? written->getDictionaryFromObject(pageResources->get("Pattern")) : nullptr;
    QVERIFY(patterns);
    QCOMPARE(patterns->getCount(), size_t(2));
    const PDFDictionary* writtenOld = written->getDictionaryFromObject(patterns->get("P0"));
    const PDFDictionary* writtenNew = written->getDictionaryFromObject(patterns->get("P1"));
    QVERIFY(writtenOld && writtenNew);
    QCOMPARE(numbers(value(written->getObject(writtenOld->get("Shading")), "Coords")), Reals({ 0, 0, 100, 0 }));
    QCOMPARE(numbers(value(written->getObject(writtenNew->get("Shading")), "Coords")), Reals({ 0, 0, 60, 0 }));

    // The stroke of a path with a stroke pattern: the other paint is edited the same way
    ContentGroupsFixture strokes(shadingDocument("/Pattern CS /P0 SCN 0 0 10 10 re S", axial(exponential({ 1, 0, 0 }, { 0, 0, 1 }, 1))));
    const Key strokesKey = strokes.page();
    const PDFContentNodeReference stroked = strokes.node(strokesKey, Kind::Path);
    QVERIFY(!strokes.execute(PDFContentGroupCommands::createEditShading(stroked, false, *model), &errorText));
    QCOMPARE(errorText, QStringLiteral("The object has no shading."));
    QVERIFY2(strokes.execute(PDFContentGroupCommands::createEditShading(stroked, true, *model), &errorText), qPrintable(errorText));
    QCOMPARE(strokes.written(strokesKey), QByteArray("/Pattern CS /P0 SCN q /Pattern CS /P1 SCN 0 0 10 10 re S Q"));
}

void ContentGroupsTest::editOperatorNewObject()
{
    // "/Sh0 sh" twice; the first one is edited: it paints a new shading object under a new name of the /Shading
    // resources, the second operator and /Sh0 are what they were
    const QByteArray content = "/Sh0 sh /Sh0 sh";
    ContentGroupsFixture fixture(shadingDocument(content, axial(exponential({ 1, 0, 0 }, { 0, 0, 1 }, 1))));
    const Key key = fixture.page();
    const PDFContentNodeReference first = fixture.node(key, Kind::Shading, 0);
    const PDFContentNodeReference second = fixture.node(key, Kind::Shading, 1);
    QVERIFY(first.isValid() && second.isValid());
    const PDFObject originalBefore = fixture.resource(key, Category::Shading, "Sh0");

    std::optional<PDFContentShadingModel> model = PDFShadingWriter::read(fixture.session(), originalBefore, nullptr);
    QVERIFY(model && model->isEditable);
    model->end = QPointF(60, 0);

    const PDFInteger objectNumberBefore = fixture.session()->getNextNewObjectNumber();
    QString errorText;
    QVERIFY2(fixture.execute(PDFContentGroupCommands::createEditShading(first, false, *model), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), QByteArray("/Sh1 sh /Sh0 sh"));

    const PDFObjectReference created(objectNumberBefore, PDFContentEditSession::NEW_OBJECT_GENERATION);
    const PDFContentResources resources = fixture.resources(key);
    QCOMPARE(count(resources, Category::Shading), size_t(2));
    QCOMPARE(resources.getObject(Category::Shading, "Sh0"), originalBefore);
    QCOMPARE(resources.getObject(Category::Shading, "Sh1"), PDFObject::createReference(created));
    QCOMPARE(numbers(value(fixture.session()->getNewObject(created), "Coords")), Reals({ 0, 0, 60, 0 }));
    QCOMPARE(numbers(value(fixture.session()->getObject(originalBefore), "Coords")), Reals({ 0, 0, 100, 0 }));
    QCOMPARE(fixture.get(first)->getData().resourceName, QByteArray("Sh1"));
    QCOMPARE(fixture.get(second)->getData().resourceName, QByteArray("Sh0"));

    // The edited node is read again with its new shading: the same model is refused as unchanged
    const PDFContentCommandPointer again = PDFContentGroupCommands::createEditShading(first, false, *model);
    QVERIFY(!fixture.execute(again, &errorText));
    QVERIFY(again->isRefusedAsUnchanged());

    QVERIFY(fixture.session()->undo().has_value());
    QCOMPARE(fixture.written(key), content);
}

void ContentGroupsTest::editStops()
{
    // A stop added at 0.5 (green): the new shading has a stitching function of two pieces with /Bounds [0.5]
    ContentGroupsFixture fixture(shadingDocument("/Pattern cs /P0 scn 0 0 10 10 re f", axial(exponential({ 1, 0, 0 }, { 0, 0, 1 }, 1))));
    const Key key = fixture.page();
    const PDFContentNodeReference path = fixture.node(key, Kind::Path);

    std::optional<PDFContentShadingModel> model = PDFShadingWriter::read(fixture.session(), fixture.resource(key, Category::Shading, "Sh0"), nullptr);
    QVERIFY(model && model->stops.size() == 2);
    model->stops.insert(model->stops.begin() + 1, PDFContentShadingStop{ 0.5, { 0, 1, 0 }, 1.0 });

    QString errorText;
    QVERIFY2(fixture.execute(PDFContentGroupCommands::createEditShading(path, false, *model), &errorText), qPrintable(errorText));
    const PDFObject function = value(value(overridePattern(fixture, path), "Shading"), "Function");
    QCOMPARE(value(function, "FunctionType"), PDFObject::createInteger(3));
    QCOMPARE(numbers(value(function, "Bounds")), Reals({ 0.5 }));
    QCOMPARE(numbers(value(function, "Encode")), Reals({ 0, 1, 0, 1 }));
    QCOMPARE(value(function, "Functions").getArray()->getCount(), size_t(2));
    QCOMPARE(numbers(value(value(function, "Functions").getArray()->getItem(0), "C1")), Reals({ 0, 1, 0 }));
    QCOMPARE(numbers(value(value(function, "Functions").getArray()->getItem(1), "C0")), Reals({ 0, 1, 0 }));

    // The node is read with its three stops now
    const std::optional<PDFContentShadingModel> read = PDFShadingWriter::read(fixture.session(), value(overridePattern(fixture, path), "Shading"), nullptr);
    QVERIFY(read && read->isExact);
    QCOMPARE(stopsText(read->stops), QByteArray("0:[1 0 0]^1 | 0.5:[0 1 0]^1 | 1:[0 0 1]^1"));
}

void ContentGroupsTest::editSampledFirstChange()
{
    // A shading with a PostScript calculator function { dup mul }: reading the model for the card changes nothing; the
    // first EditShading gives the node a shading with a stitching function of the 15 pieces between the 16 samples
    ContentGroupsFixture fixture(shadingDocument("/Pattern cs /P0 scn 0 0 10 10 re f", [](PDFDocumentBuilder* builder)
    {
        const PDFObject function = Documents::addStreamObject(builder, { { "FunctionType", PDFObject::createInteger(4) },
                                                                         { "Domain", Documents::createIntegerArrayObject({ 0, 1 }) },
                                                                         { "Range", Documents::createIntegerArrayObject({ 0, 1 }) } }, "{ dup mul }");
        return axial(function, "DeviceGray");
    }));
    const Key key = fixture.page();
    const PDFContentNodeReference path = fixture.node(key, Kind::Path);
    const PDFObjectReference original = fixture.pattern(key, "P0");
    const PDFObject originalBefore = fixture.session()->getObjectByReference(original);

    std::optional<PDFContentShadingModel> model = PDFShadingWriter::read(fixture.session(), value(originalBefore, "Shading"), nullptr);
    QVERIFY(model && model->isEditable);
    QVERIFY(!model->isExact);
    QCOMPARE(model->stops.size(), size_t(16));

    // Nothing was created or replaced by the reading; the model given back unchanged is refused as unchanged
    QCOMPARE(fixture.session()->getNextNewObjectNumber(), PDFInteger(1));
    QCOMPARE(fixture.session()->getReplacedObjectCount(), size_t(0));
    QString errorText;
    const PDFContentCommandPointer unchanged = PDFContentGroupCommands::createEditShading(path, false, *model);
    QVERIFY(!fixture.execute(unchanged, &errorText));
    QVERIFY(unchanged->isRefusedAsUnchanged());
    QCOMPARE(fixture.session()->getObjectByReference(original), originalBefore);

    model->end = QPointF(60, 0);
    QVERIFY2(fixture.execute(PDFContentGroupCommands::createEditShading(path, false, *model), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.session()->getObjectByReference(original), originalBefore);

    const PDFObject function = value(value(overridePattern(fixture, path), "Shading"), "Function");
    QCOMPARE(value(function, "FunctionType"), PDFObject::createInteger(3));
    const PDFObject functions = value(function, "Functions");
    QVERIFY(functions.isArray());
    QCOMPARE(functions.getArray()->getCount(), size_t(15));
    const Reals bounds = numbers(value(function, "Bounds"));
    QCOMPARE(bounds.size(), size_t(14));
    for (size_t j = 0; j < bounds.size(); ++j)
    {
        QVERIFY(std::abs(bounds[j] - PDFReal(j + 1) / 15.0) < 1e-12);
    }

    // The piece 3 runs from (3/15)^2 = 0.04 to (4/15)^2 = 0.0711..., linear
    const PDFObject piece = functions.getArray()->getItem(3);
    QVERIFY(std::abs(numbers(value(piece, "C0")).at(0) - 0.04) < 1e-6);
    QVERIFY(std::abs(numbers(value(piece, "C1")).at(0) - 16.0 / 225.0) < 1e-6);
    QCOMPARE(value(piece, "N"), PDFObject::createReal(1.0));
}

void ContentGroupsTest::editSpace()
{
    // The space of a shading from black to white in DeviceGray is changed to DeviceRGB; the stops are converted by
    // the caller with PDFContentColorConverter (ISO 32000-2, 10.4.2: r = g = b = gray)
    const QByteArray content = "/Pattern cs /P0 scn 0 0 10 10 re f";
    ContentGroupsFixture fixture(shadingDocument(content, axial(exponential({ 0 }, { 1 }, 1), "DeviceGray")));
    const Key key = fixture.page();
    const PDFContentNodeReference path = fixture.node(key, Kind::Path);

    std::optional<PDFContentShadingModel> model = PDFShadingWriter::read(fixture.session(), fixture.resource(key, Category::Shading, "Sh0"), nullptr);
    QVERIFY(model && model->isEditable);
    QCOMPARE(model->space.family, PDFContentColorFamily::DeviceGray);

    const PDFContentColorSpace rgb = PDFContentColorSpace::createDevice(PDFContentColorFamily::DeviceRGB);
    QString errorText;
    for (PDFContentShadingStop& stop : model->stops)
    {
        const std::optional<PDFContentColor> converted = PDFContentColorConverter::convert(fixture.session(), PDFContentColor{ model->space, stop.color }, rgb, RenderingIntent::RelativeColorimetric, &errorText);
        QVERIFY2(converted.has_value(), qPrintable(errorText));
        stop.color = converted->components;
    }
    model->space = rgb;
    QCOMPARE(stopsText(model->stops), QByteArray("0:[0 0 0]^1 | 1:[1 1 1]^1"));

    const PDFContentCommandPointer command = PDFContentGroupCommands::createEditShading(path, false, *model);
    QVERIFY2(fixture.execute(command, &errorText), qPrintable(errorText));
    const PDFObject shading = value(overridePattern(fixture, path), "Shading");
    QCOMPARE(value(shading, "ColorSpace"), PDFObject::createName("DeviceRGB"));
    QCOMPARE(numbers(value(value(shading, "Function"), "C0")), Reals({ 0, 0, 0 }));
    QCOMPARE(numbers(value(value(shading, "Function"), "C1")), Reals({ 1, 1, 1 }));
    QCOMPARE(fixture.session()->getUndoStack()->getCount(), size_t(1));

    // The script names the new space; replayed on a fresh session it gives the same shading
    const QJsonObject json = command->toJson();
    QCOMPARE(json.value("shading").toObject().value("space").toString(), QStringLiteral("DeviceRGB"));

    ContentGroupsFixture replay(shadingDocument(content, axial(exponential({ 0 }, { 1 }, 1), "DeviceGray")));
    const Key replayKey = replay.page();
    std::vector<QString> errors;
    const PDFContentCommandPointer read = Factory::fromJson(json, replay.session(), QStringLiteral("operations.items[0]"), &errors);
    QVERIFY2(read && errors.empty(), errors.empty() ? "no command" : qPrintable(errors.front()));
    QVERIFY2(replay.execute(read, &errorText), qPrintable(errorText));
    QCOMPARE(overridePattern(replay, replay.node(replayKey, Kind::Path)), overridePattern(fixture, path));
    QCOMPARE(read->toJson(), json);

    // Three components for a space of one: the text of the check of a color, the model unchanged
    ContentGroupsFixture wrong(shadingDocument(content, axial(exponential({ 0 }, { 1 }, 1), "DeviceGray")));
    const Key wrongKey = wrong.page();
    PDFContentShadingModel mixed = *model;
    mixed.space = PDFContentColorSpace::createDevice(PDFContentColorFamily::DeviceGray);
    QVERIFY(!wrong.execute(PDFContentGroupCommands::createEditShading(wrong.node(wrongKey, Kind::Path), false, mixed), &errorText));
    QVERIFY(!errorText.isEmpty());
    QCOMPARE(wrong.written(wrongKey), content);
}

void ContentGroupsTest::editMerged()
{
    // Three commands of one drag of the end point (one merge key, as the fields of the card Node of EditPath): one
    // step of undo, and of their three new objects the session keeps the last one
    const QByteArray content = "/Pattern cs /P0 scn 0 0 10 10 re f";
    ContentGroupsFixture fixture(shadingDocument(content, axial(exponential({ 1, 0, 0 }, { 0, 0, 1 }, 1))));
    const Key key = fixture.page();
    const PDFContentNodeReference path = fixture.node(key, Kind::Path);

    std::optional<PDFContentShadingModel> model = PDFShadingWriter::read(fixture.session(), fixture.resource(key, Category::Shading, "Sh0"), nullptr);
    QVERIFY(model && model->isEditable);

    const PDFInteger objectNumberBefore = fixture.session()->getNextNewObjectNumber();
    QString errorText;
    for (const PDFReal x : { 60.0, 70.0, 80.0 })
    {
        model->end = QPointF(x, 0);
        QVERIFY2(fixture.execute(PDFContentGroupCommands::createEditShading(path, false, *model, 7), &errorText), qPrintable(errorText));
    }

    QCOMPARE(fixture.session()->getUndoStack()->getCount(), size_t(1));
    const PDFInteger generation = PDFContentEditSession::NEW_OBJECT_GENERATION;
    QVERIFY(fixture.session()->getNewObject(PDFObjectReference(objectNumberBefore, generation)).isNull());
    QVERIFY(fixture.session()->getNewObject(PDFObjectReference(objectNumberBefore + 1, generation)).isNull());
    QVERIFY(!fixture.session()->getNewObject(PDFObjectReference(objectNumberBefore + 2, generation)).isNull());

    const std::optional<PDFContentColorValue> color = fixture.overrideColor(path);
    QVERIFY(color.has_value());
    QCOMPARE(color->patternObject, PDFObject::createReference(PDFObjectReference(objectNumberBefore + 2, generation)));
    QCOMPARE(numbers(value(value(overridePattern(fixture, path), "Shading"), "Coords")), Reals({ 0, 0, 80, 0 }));

    // One undo gives the content of the document
    QVERIFY(fixture.session()->undo().has_value());
    QCOMPARE(fixture.written(key), content);
    QVERIFY(!fixture.session()->getUndoStack()->canUndo());

    // The other paint of the same node is another step
    QVERIFY(fixture.session()->redo().has_value());
    ContentGroupsFixture both(shadingDocument("/Pattern cs /P0 scn /Pattern CS /P0 SCN 0 0 10 10 re B", axial(exponential({ 1, 0, 0 }, { 0, 0, 1 }, 1))));
    const Key bothKey = both.page();
    const PDFContentNodeReference painted = both.node(bothKey, Kind::Path);
    model->end = QPointF(60, 0);
    QVERIFY2(both.execute(PDFContentGroupCommands::createEditShading(painted, false, *model, 7), &errorText), qPrintable(errorText));
    QVERIFY2(both.execute(PDFContentGroupCommands::createEditShading(painted, true, *model, 7), &errorText), qPrintable(errorText));
    QCOMPARE(both.session()->getUndoStack()->getCount(), size_t(2));
}

void ContentGroupsTest::editMergeKey()
{
    // The merge follows the rule of EditPath: the same key other than 0 of the same node and paint. Two changes
    // without a key (two clicks of the card), and two changes of different keys (a stop moved, then a stop added),
    // are two steps of undo each; the key is a part of the script.
    const QByteArray content = "/Pattern cs /P0 scn 0 0 10 10 re f";
    ContentGroupsFixture fixture(shadingDocument(content, axial(exponential({ 1, 0, 0 }, { 0, 0, 1 }, 1))));
    const Key key = fixture.page();
    const PDFContentNodeReference path = fixture.node(key, Kind::Path);
    std::optional<PDFContentShadingModel> model = PDFShadingWriter::read(fixture.session(), fixture.resource(key, Category::Shading, "Sh0"), nullptr);
    QVERIFY(model && model->isEditable);

    // No key: never merged
    QString errorText;
    model->end = QPointF(60, 0);
    QVERIFY2(fixture.execute(PDFContentGroupCommands::createEditShading(path, false, *model), &errorText), qPrintable(errorText));
    model->end = QPointF(70, 0);
    QVERIFY2(fixture.execute(PDFContentGroupCommands::createEditShading(path, false, *model), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.session()->getUndoStack()->getCount(), size_t(2));

    // A key after a command without one is a new step; the same key again is merged into it
    model->end = QPointF(80, 0);
    QVERIFY2(fixture.execute(PDFContentGroupCommands::createEditShading(path, false, *model, 1), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.session()->getUndoStack()->getCount(), size_t(3));
    model->end = QPointF(90, 0);
    QVERIFY2(fixture.execute(PDFContentGroupCommands::createEditShading(path, false, *model, 1), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.session()->getUndoStack()->getCount(), size_t(3));

    // Another key (another change of the same shading): a new step
    model->stops.insert(model->stops.begin() + 1, PDFContentShadingStop{ 0.5, { 0.0, 1.0, 0.0 }, 1.0 });
    const PDFContentCommandPointer added = PDFContentGroupCommands::createEditShading(path, false, *model, 2);
    QVERIFY2(fixture.execute(added, &errorText), qPrintable(errorText));
    QCOMPARE(fixture.session()->getUndoStack()->getCount(), size_t(4));

    // One undo takes the added stop only: the end point of the merged step stays
    QVERIFY(fixture.session()->undo().has_value());
    QCOMPARE(numbers(value(value(overridePattern(fixture, path), "Shading"), "Coords")), Reals({ 0, 0, 90, 0 }));
    QVERIFY(fixture.session()->undo().has_value());
    QCOMPARE(numbers(value(value(overridePattern(fixture, path), "Shading"), "Coords")), Reals({ 0, 0, 70, 0 }));

    // The script: "mergeKey" only for a key; read again; a key, which is no whole number, is refused
    QCOMPARE(added->toJson().value("mergeKey").toInteger(), qint64(2));
    QVERIFY(!PDFContentGroupCommands::createEditShading(path, false, *model)->toJson().contains("mergeKey"));
    std::vector<QString> errors;
    const PDFContentCommandPointer read = Factory::fromJson(added->toJson(), fixture.session(), QStringLiteral("operations.items[0]"), &errors);
    QVERIFY2(read && errors.empty(), errors.empty() ? "no command" : qPrintable(errors.front()));
    QCOMPARE(read->toJson().value("mergeKey").toInteger(), qint64(2));
    QJsonObject wrong = added->toJson();
    wrong.insert("mergeKey", QStringLiteral("x"));
    QVERIFY(!Factory::fromJson(wrong, fixture.session(), QStringLiteral("operations.items[0]"), &errors));
    QVERIFY(!errors.empty());
}

void ContentGroupsTest::editRefusals()
{
    // A page with a path filled with the axial shading pattern /P0, a path filled with the pattern /PM of a mesh
    // shading (a free-form triangle mesh of one triangle, ISO 32000-2, 8.7.4.5.5), a path with a plain color and an
    // image
    const QByteArray content = "/Pattern cs /P0 scn 0 0 10 10 re f /PM scn 20 0 10 10 re f 1 0 0 rg 40 0 10 10 re f /Im1 Do";
    ContentGroupsFixture fixture(Documents::createDocument(content, [](PDFDocumentBuilder* builder)
    {
        const PDFObject mesh = Documents::addStreamObject(builder, { { "ShadingType", PDFObject::createInteger(4) },
                                                                     { "ColorSpace", PDFObject::createName("DeviceRGB") },
                                                                     { "BitsPerCoordinate", PDFObject::createInteger(8) },
                                                                     { "BitsPerComponent", PDFObject::createInteger(8) },
                                                                     { "BitsPerFlag", PDFObject::createInteger(8) },
                                                                     { "Decode", Documents::createIntegerArrayObject({ 0, 100, 0, 100, 0, 1, 0, 1, 0, 1 }) } },
                                                          QByteArray("\x00\x00\x00\xFF\x00\x00" "\x00\xFF\x00\x00\xFF\x00" "\x00\x00\xFF\x00\x00\xFF", 18));
        const PDFObject axialPattern = Documents::addObject(builder, Documents::createDictionaryObject({ { "PatternType", PDFObject::createInteger(2) }, { "Shading", axial(exponential({ 1, 0, 0 }, { 0, 0, 1 }, 1)) } }));
        const PDFObject meshPattern = Documents::addObject(builder, Documents::createDictionaryObject({ { "PatternType", PDFObject::createInteger(2) }, { "Shading", mesh } }));

        PDFDictionaryBuilder resources;
        resources.addEntry(PDFInplaceOrMemoryString("Pattern"), Documents::createDictionaryObject({ { "P0", axialPattern }, { "PM", meshPattern } }));
        resources.addEntry(PDFInplaceOrMemoryString("XObject"), Documents::createDictionaryObject({ { "Im1", addImage(builder) } }));
        return resources;
    }));
    const Key key = fixture.page();
    const PDFContentNodeReference shaded = fixture.node(key, Kind::Path, 0);
    const PDFContentNodeReference meshed = fixture.node(key, Kind::Path, 1);
    const PDFContentNodeReference plain = fixture.node(key, Kind::Path, 2);
    const PDFContentNodeReference image = fixture.node(key, Kind::Image);
    QVERIFY(shaded.isValid() && meshed.isValid() && plain.isValid() && image.isValid());
    const QByteArray before = fixture.written(key);

    const PDFContentShadingModel model = axialModel({ { 0.0, { 1, 0, 0 }, 1.0 }, { 1.0, { 0, 1, 0 }, 1.0 } });
    QString errorText;

    // No shading: a plain color, an image, no node
    QVERIFY(!fixture.execute(PDFContentGroupCommands::createEditShading(plain, false, model), &errorText));
    QCOMPARE(errorText, QStringLiteral("The object has no shading."));
    QVERIFY(!fixture.execute(PDFContentGroupCommands::createEditShading(image, false, model), &errorText));
    QCOMPARE(errorText, QStringLiteral("The object has no shading."));
    QVERIFY(!fixture.execute(PDFContentGroupCommands::createEditShading(PDFContentNodeReference(), false, model), &errorText));
    QVERIFY(!errorText.isEmpty());

    // A mesh shading
    QVERIFY(!fixture.execute(PDFContentGroupCommands::createEditShading(meshed, false, model), &errorText));
    QCOMPARE(errorText, QStringLiteral("Only axial and radial shadings can be edited."));

    // What the check of the model refuses: equal end points, one stop
    PDFContentShadingModel samePoints = model;
    samePoints.end = samePoints.start;
    QVERIFY(!fixture.execute(PDFContentGroupCommands::createEditShading(shaded, false, samePoints), &errorText));
    QCOMPARE(errorText, QStringLiteral("The start and the end of an axial shading are the same point."));
    PDFContentShadingModel oneStop = model;
    oneStop.stops.pop_back();
    QVERIFY(!fixture.execute(PDFContentGroupCommands::createEditShading(shaded, false, oneStop), &errorText));
    QCOMPARE(errorText, QStringLiteral("A shading needs at least two color stops."));

    // The model is unchanged by every refusal, and no new object is left
    QCOMPARE(fixture.written(key), before);
    QVERIFY(!fixture.session()->getUndoStack()->canUndo());
    QCOMPARE(fixture.session()->getNextNewObjectNumber(), PDFInteger(1));

    // The good model is accepted
    QVERIFY2(fixture.execute(PDFContentGroupCommands::createEditShading(shaded, false, model), &errorText), qPrintable(errorText));

    // A path of the cell of an uncolored tiling pattern (ISO 32000-2, 8.7.3.3: no shading there; the page of
    // Documents::createTwoTilingPatternsDocument paints with the uncolored pattern /PU)
    ContentGroupsFixture cells(Documents::createTwoTilingPatternsDocument());
    const Key cellsKey = cells.page();
    const Key cell = Key::createPatternCell(cells.pattern(cellsKey, "PU"));
    QVERIFY(cells.loadContainer(cell));
    QVERIFY(cells.session()->getContainer(cell)->isColorIgnored());
    QVERIFY(!cells.execute(PDFContentGroupCommands::createEditShading(cells.node(cell, Kind::Path), false, model), &errorText));
    QCOMPARE(errorText, QStringLiteral("A shading cannot be used inside of the cell of an uncolored pattern."));
    QVERIFY(cells.session()->getContainer(cell)->isUnchanged());
}

void ContentGroupsTest::editUnchanged()
{
    // The model read from the node and given back: refused as unchanged, nothing is created
    ContentGroupsFixture fixture(shadingDocument("/Pattern cs /P0 scn 0 0 10 10 re f /Sh0 sh",
                                                 axial(stitching({ exponential({ 1, 0, 0 }, { 0, 1, 0 }, 2), exponential({ 0, 0, 1 }, { 1, 1, 1 }, 1) }, { 0.5 }, { 0, 1, 0, 1 }))));
    const Key key = fixture.page();
    const PDFContentNodeReference path = fixture.node(key, Kind::Path);
    const PDFContentNodeReference painted = fixture.node(key, Kind::Shading);
    QVERIFY(path.isValid() && painted.isValid());

    const std::optional<PDFContentShadingModel> model = PDFShadingWriter::read(fixture.session(), fixture.resource(key, Category::Shading, "Sh0"), nullptr);
    QVERIFY(model && model->isEditable && model->isExact);
    QCOMPARE(model->stops.size(), size_t(4));

    QString errorText;
    for (const PDFContentNodeReference& node : { path, painted })
    {
        const PDFContentCommandPointer command = PDFContentGroupCommands::createEditShading(node, false, *model);
        QVERIFY(!fixture.execute(command, &errorText));
        QVERIFY(command->isRefusedAsUnchanged());
    }

    // An exponent nothing uses (of the last stop, of the first stop of the hard edge) and a difference below 1e-9
    // are no change
    PDFContentShadingModel same = *model;
    same.stops[1].exponent = 4.0;
    same.stops[3].exponent = 9.0;
    same.stops[0].color[0] -= 1e-12;
    const PDFContentCommandPointer sameCommand = PDFContentGroupCommands::createEditShading(path, false, same);
    QVERIFY(!fixture.execute(sameCommand, &errorText));
    QVERIFY(sameCommand->isRefusedAsUnchanged());
    QVERIFY(!fixture.session()->getUndoStack()->canUndo());
    QCOMPARE(fixture.session()->getNextNewObjectNumber(), PDFInteger(1));

    // An exponent, which is used, is a change; so is an extension
    PDFContentShadingModel other = *model;
    other.stops[0].exponent = 3.0;
    QVERIFY2(fixture.execute(PDFContentGroupCommands::createEditShading(path, false, other), &errorText), qPrintable(errorText));
    PDFContentShadingModel extended = *model;
    extended.isExtendedAfter = true;
    QVERIFY2(fixture.execute(PDFContentGroupCommands::createEditShading(painted, false, extended), &errorText), qPrintable(errorText));
}

void ContentGroupsTest::editUndoRedoJson()
{
    const QByteArray content = "/Pattern cs /P0 scn 0 0 10 10 re f";
    const PDFObject shading = axial(exponential({ 1, 0, 0 }, { 0, 0, 1 }, 1));
    ContentGroupsFixture fixture(shadingDocument(content, shading, { 1, 0, 0, 1, 5, 6 }));
    const Key key = fixture.page();
    const PDFContentNodeReference path = fixture.node(key, Kind::Path);

    PDFContentShadingModel model = axialModel({ { 0.0, { 1, 0, 0 }, 2.0 }, { 0.25, { 0, 1, 0 }, 1.0 }, { 1.0, { 0, 0, 1 }, 1.0 } });
    model.end = QPointF(60, 0);
    model.isExtendedAfter = false;

    const PDFContentCommandPointer command = PDFContentGroupCommands::createEditShading(path, false, model);
    QString errorText;
    QVERIFY2(fixture.execute(command, &errorText), qPrintable(errorText));
    const QByteArray applied = "/Pattern cs /P0 scn q /Pattern cs /P1 scn 0 0 10 10 re f Q";
    QCOMPARE(fixture.written(key), applied);
    QCOMPARE(command->getPageIndex(), PDFInteger(0));
    const PDFObject pattern = overridePattern(fixture, path);
    QVERIFY(pattern.isDictionary());

    // Undo gives the content of the document, redo the changed one with the same object
    QVERIFY(fixture.session()->undo().has_value());
    QCOMPARE(fixture.written(key), content);
    QVERIFY(!fixture.overrideColor(path).has_value());
    QVERIFY(fixture.session()->redo().has_value());
    QCOMPARE(fixture.written(key), applied);
    QCOMPARE(overridePattern(fixture, path), pattern);

    // The script: the model; the space only, when the command changes it
    const QJsonObject json = command->toJson();
    QCOMPARE(json.value("type").toString(), QStringLiteral("edit_shading"));
    QVERIFY(json.value("id").isString());
    QCOMPARE(json.value("stroke").toBool(true), false);
    const QJsonObject shadingJson = json.value("shading").toObject();
    QCOMPARE(shadingJson.value("type").toString(), QStringLiteral("axial"));
    QCOMPARE(shadingJson.value("coords").toArray(), QJsonArray({ 0, 0, 60, 0 }));
    QCOMPARE(shadingJson.value("extend").toArray(), QJsonArray({ true, false }));
    QVERIFY(!shadingJson.contains("space"));
    const QJsonArray stops = shadingJson.value("stops").toArray();
    QCOMPARE(stops.size(), 3);
    QCOMPARE(stops[0].toObject().value("offset").toDouble(-1), 0.0);
    QCOMPARE(stops[0].toObject().value("color").toArray(), QJsonArray({ 1, 0, 0 }));
    QCOMPARE(stops[0].toObject().value("exponent").toDouble(), 2.0);
    QCOMPARE(stops[1].toObject().value("offset").toDouble(), 0.25);
    QCOMPARE(stops[2].toObject().value("color").toArray(), QJsonArray({ 0, 0, 1 }));

    ContentGroupsFixture replay(shadingDocument(content, shading, { 1, 0, 0, 1, 5, 6 }));
    const Key replayKey = replay.page();
    std::vector<QString> errors;
    const PDFContentCommandPointer read = Factory::fromJson(json, replay.session(), QStringLiteral("operations.items[0]"), &errors);
    QVERIFY2(read && errors.empty(), errors.empty() ? "no command" : qPrintable(errors.front()));
    QVERIFY2(replay.execute(read, &errorText), qPrintable(errorText));
    QCOMPARE(replay.written(replayKey), applied);
    QCOMPARE(overridePattern(replay, replay.node(replayKey, Kind::Path)), pattern);
    QCOMPARE(read->toJson(), json);

    // A script, which is none: another type, three coordinates, more stops than a shading has, an unknown key
    auto refused = [&replay, &json](const QString& key, const QJsonValue& value)
    {
        QJsonObject changedShading = json.value("shading").toObject();
        changedShading.insert(key, value);
        QJsonObject changed = json;
        changed.insert("shading", changedShading);
        std::vector<QString> texts;
        const PDFContentCommandPointer result = Factory::fromJson(changed, replay.session(), QStringLiteral("operations.items[0]"), &texts);
        return (!result && !texts.empty()) ? texts.front() : QString();
    };
    QVERIFY(refused(QStringLiteral("type"), QStringLiteral("mesh")).contains(QStringLiteral("is expected")));
    QVERIFY(refused(QStringLiteral("coords"), QJsonArray({ 0, 0, 60 })).contains(QStringLiteral("is expected")));
    QVERIFY(refused(QStringLiteral("unknown"), 1).contains(QStringLiteral("is expected")));
    QVERIFY(refused(QStringLiteral("space"), QStringLiteral("/Nothing")).contains(QStringLiteral("color space")));
    QJsonArray manyStops;
    for (int i = 0; i <= int(PDFShadingWriter::MAXIMUM_STOPS); ++i)
    {
        manyStops.append(stops[0]);
    }
    QVERIFY(refused(QStringLiteral("stops"), manyStops).contains(QStringLiteral("A shading cannot have more than 256 color stops.")));
}

int main(int argc, char** argv)
{
    // The offscreen platform of Qt finds no font of the system on Windows without a font folder (the row
    // uncoloredCellText adds a text, whose fallback font is made from a font of the system) - as the main of
    // tst_contenttextcommandstest.cpp
#ifdef Q_OS_WIN
    if (qEnvironmentVariableIsEmpty("QT_QPA_FONTDIR"))
    {
        qputenv("QT_QPA_FONTDIR", qgetenv("WINDIR").isEmpty() ? QByteArray("C:/Windows/Fonts") : qgetenv("WINDIR") + "/Fonts");
    }
#endif

    QGuiApplication application(argc, argv);
    ContentGroupsTest test;
    QTEST_SET_MAIN_SOURCE_PATH
    return QTest::qExec(&test, argc, argv);
}

#include "tst_contentgroupstest.moc"
