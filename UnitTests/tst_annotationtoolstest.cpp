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

#include "contenttestdocuments.h"
#include "pdfadvancedtools.h"
#include "pdfannotationmanipulator.h"
#include "pdfannotationproperties.h"
#include "pdfannotationstyle.h"
#include "pdfcms.h"
#include "pdfcompiler.h"
#include "pdfdeferreddeletion.h"
#include "pdfdocumentbuilder.h"
#include "pdfdrawspacecontroller.h"
#include "pdfdrawwidget.h"
#include "pdfsnapper.h"
#include "pdfutils.h"
#include "pdfwidgetannotation.h"
#include "pdfwidgetformmanager.h"
#include "pdfwidgettool.h"

#include <QtTest>
#include <QApplication>
#include <QClipboard>
#include <QDrag>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QLibraryInfo>
#include <QMimeData>
#include <QPainter>
#include <QProcess>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QTimer>
#include <QWindow>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <thread>

using namespace pdf;

/// Tests of the annotation tools and of the annotation manager: the activation of the
/// tools, the setters of the variants, the storage of the styles, the requests of the
/// tools and of the manager to the application, the read only mode, the operations, the
/// colors of the view, the lock badge and the annotations selectable by the text
/// selection tool.
class AnnotationToolsTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void deletionRespectsFlags_data();
    void deletionRespectsFlags();
    void activationOfTools();
    void variantSetters();
    void freeTextStyleBounds();
    void styleStorageInterface();
    void creationRequests();
    void managerRequests();
    void menuRequestContext();
    void readOnlyManager();
    void fillAndHidden();
    void deleteAnnotationsOneStep();
    void viewColorsSelection();
    void liveMove();
    void liveMoveCallout();
    void lockBadge();
    void selectionLook();
    void selectTextPassThrough();
    void persistentCreationTools();
    void toolDestroyedWhileActive();
    void reviewReadOnlyMultiSelection();
    void reviewHiddenLeavesSelection();
    void reviewAnnotationsOutsideOfView();
    void noteIconIsMemo();
    void reviewLinksSelected();
    void reviewLinksMovable();
    void reviewLinkDragPans();
    void ownerRetiredFromEmissions_data();
    void ownerRetiredFromEmissions();
    void proxyOwnerRetiredFromEmissions_data();
    void proxyOwnerRetiredFromEmissions();
    void toolRetiredAlone_data();
    void toolRetiredAlone();
    void managerRetiredAlone();
    void retiredCanvasIsInert();
    void managersOutliveTheirProxy();
    void viewClosedDuringDrag();
    void viewClosedDuringDragLoop();
    void reviewHighlightedAnnotation();
    void reviewSpecificationShapeTypes();
    void reviewPickToolViewColors();
    void snapPointsOfRotatedPage_data();
    void snapPointsOfRotatedPage();
    void reviewInteractionHitTestCost();
    void reviewInkStrokeSmooth();
    void inkPathDrawnByThreads();
    void reviewInkMouseStrokes();
    void reviewFreehandClickAndPreview();
    void reviewCursorFollowsState();
    void exactPagePoints();
};

void AnnotationToolsTest::initTestCase()
{
    qRegisterMetaType<PDFAnnotationCreationRequest>();
    qRegisterMetaType<PDFAnnotationMenuRequest>();
}

/// Fixture with a document without the modifications applied
struct AnnotationFixture
{
    pdf::PDFDocument document;
    pdf::PDFCMSManager cms{nullptr};
    pdf::PDFWidget widget{&cms, pdf::RendererEngine::QPainter, nullptr};
    pdf::PDFWidgetAnnotationManager annotations{widget.getDrawWidgetProxy(), nullptr};
    pdf::PDFToolManager tools{widget.getDrawWidgetProxy(), nullptr};

    explicit AnnotationFixture(pdf::PDFDocument doc) : document(std::move(doc))
    {
        widget.resize(800, 800);
        widget.getDrawWidget()->getWidget()->resize(800, 800);
        widget.setAnnotationManager(&annotations);
        pdf::PDFModifiedDocument modified(&document, nullptr);
        widget.setDocument(modified, {});
        annotations.setDocument(modified);
        tools.setDocument(modified);
    }

    ~AnnotationFixture()
    {
        tools.setDocument(pdf::PDFModifiedDocument());
        annotations.setDocument(pdf::PDFModifiedDocument());
        widget.setDocument(pdf::PDFModifiedDocument(), {});
        widget.setAnnotationManager(nullptr);
    }
};

/// Widget with the annotation manager and the tool manager. Modified documents of both
/// managers are applied as the application does it. Input goes through the draw widget
/// (tools, annotations).
struct ToolsFixture
{
    PDFDocumentPointer document;
    PDFCMSManager cms{ nullptr };
    PDFWidget widget{ &cms, RendererEngine::QPainter, nullptr };
    PDFWidgetAnnotationManager annotations{ widget.getDrawWidgetProxy(), nullptr };
    PDFToolManager tools{ widget.getDrawWidgetProxy(), nullptr };
    int modificationCount = 0;

    explicit ToolsFixture(PDFDocument initialDocument) :
        document(new PDFDocument(std::move(initialDocument)))
    {
        widget.resize(800, 800);
        widget.getDrawWidget()->getWidget()->resize(800, 800);
        widget.setAnnotationManager(&annotations);
        widget.setToolManager(&tools);
        apply(PDFModifiedDocument(document, nullptr));

        QObject::connect(&annotations, &PDFWidgetAnnotationManager::documentModified, &annotations, [this](PDFModifiedDocument modified) { onModified(modified); });
        QObject::connect(&tools, &PDFToolManager::documentModified, &tools, [this](PDFModifiedDocument modified) { onModified(modified); });
    }

    ~ToolsFixture()
    {
        tools.setActiveTool(nullptr);
        tools.setDocument(PDFModifiedDocument());
        annotations.setDocument(PDFModifiedDocument());
        widget.setDocument(PDFModifiedDocument(), {});
        widget.setAnnotationManager(nullptr);
        widget.setToolManager(nullptr);
    }

    void onModified(PDFModifiedDocument modified)
    {
        ++modificationCount;
        PDFDocumentPointer oldDocument = document;
        document = modified;
        apply(PDFModifiedDocument(document, nullptr, modified.getFlags()));
    }

    void apply(PDFModifiedDocument modified)
    {
        widget.setDocument(modified, {});
        annotations.setDocument(modified);
        tools.setDocument(modified);
    }

    /// Adds a pick tool and activates it
    PDFPickTool* startPick(PDFPickTool::Mode mode)
    {
        PDFPickTool* tool = addTool(new PDFPickTool(proxy(), mode, &tools));
        tools.setActiveTool(tool);
        return tool;
    }

    template<typename Tool>
    Tool* addTool(Tool* tool)
    {
        tools.addTool(tool);
        tool->setDocument(PDFModifiedDocument(document, nullptr));
        return tool;
    }

    PDFDrawWidgetProxy* proxy() const { return widget.getDrawWidgetProxy(); }
    QWidget* target() const { return widget.getDrawWidget()->getWidget(); }

    QTransform pageToDevice() const
    {
        const PDFWidgetSnapshot snapshot = proxy()->getSnapshot();
        return snapshot.items.empty() ? QTransform() : snapshot.items.front().pageToDeviceMatrix;
    }

    QPoint device(const QPointF& pagePoint) const
    {
        return pageToDevice().map(pagePoint).toPoint();
    }

    void mouse(QEvent::Type type, QPoint position, Qt::MouseButton button, Qt::MouseButtons buttons, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
    {
        QMouseEvent event(type, position, target()->mapToGlobal(position), button, buttons, modifiers);
        QCoreApplication::sendEvent(target(), &event);
    }

    void moveTo(QPoint position, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
    {
        mouse(QEvent::MouseMove, position, Qt::NoButton, Qt::NoButton, modifiers);
    }

    void click(QPoint position, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
    {
        moveTo(position, modifiers);
        mouse(QEvent::MouseButtonPress, position, Qt::LeftButton, Qt::LeftButton, modifiers);
        mouse(QEvent::MouseButtonRelease, position, Qt::LeftButton, Qt::NoButton, modifiers);
    }

    void rightClick(QPoint position)
    {
        moveTo(position);
        mouse(QEvent::MouseButtonPress, position, Qt::RightButton, Qt::RightButton);
        mouse(QEvent::MouseButtonRelease, position, Qt::RightButton, Qt::NoButton);
    }

    void doubleClick(QPoint position)
    {
        click(position);
        mouse(QEvent::MouseButtonDblClick, position, Qt::LeftButton, Qt::LeftButton);
        mouse(QEvent::MouseButtonRelease, position, Qt::LeftButton, Qt::NoButton);
    }

    /// Key press through the draw widget (tools, forms, annotations)
    void key(int key, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
    {
        QKeyEvent event(QEvent::KeyPress, key, modifiers);
        QCoreApplication::sendEvent(target(), &event);
    }

    /// Key press directly to the annotation manager
    bool annotationKey(int key, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
    {
        QKeyEvent event(QEvent::KeyPress, key, modifiers);
        event.ignore();
        annotations.keyPressEvent(&widget, &event);
        return event.isAccepted();
    }

    PDFObject entry(PDFObjectReference annotation, const char* key) const
    {
        const PDFDictionary* dictionary = document->getDictionaryFromObject(document->getObjectByReference(annotation));
        return dictionary ? document->getObject(dictionary->get(key)) : PDFObject();
    }

    PDFAnnotation::Flags flags(PDFObjectReference annotation) const
    {
        const PDFAnnotationPtr parsedAnnotation = PDFAnnotation::parse(&document->getStorage(), annotation);
        return parsedAnnotation ? parsedAnnotation->getFlags() : PDFAnnotation::Flags();
    }

    std::vector<PDFObjectReference> pageAnnotations() const
    {
        return document->getCatalog()->getPage(0)->getAnnotations();
    }

    /// Draws the markers of the annotation manager (selection, handles, rubber band)
    QImage drawMarkers() const
    {
        QImage image(800, 800, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        QPainter painter(&image);
        annotations.drawPostRendering(&painter, image.rect());
        painter.end();
        return image;
    }

    /// Returns the number of pixels of the color (opaque enough, tolerance for the antialiasing)
    static int countColor(const QImage& image, const QColor& color, int tolerance = 12)
    {
        int count = 0;
        for (int y = 0; y < image.height(); ++y)
        {
            for (int x = 0; x < image.width(); ++x)
            {
                const QColor pixel = image.pixelColor(x, y);
                if (pixel.alpha() >= 100 &&
                    std::abs(pixel.red() - color.red()) <= tolerance &&
                    std::abs(pixel.green() - color.green()) <= tolerance &&
                    std::abs(pixel.blue() - color.blue()) <= tolerance)
                {
                    ++count;
                }
            }
        }
        return count;
    }

    static int countDrawn(const QImage& image)
    {
        int count = 0;
        for (int y = 0; y < image.height(); ++y)
        {
            for (int x = 0; x < image.width(); ++x)
            {
                count += qAlpha(image.pixel(x, y)) > 0 ? 1 : 0;
            }
        }
        return count;
    }
};

class AnnotationToolsTestHelper
{
public:
    AnnotationToolsTestHelper() = delete;

    static void setFlags(PDFDocumentBuilder& builder, PDFObjectReference annotation, PDFAnnotation::Flags flags)
    {
        PDFObjectFactory factory;
        factory.beginDictionary();
        factory.beginDictionaryItem("F");
        factory << PDFInteger(flags.toInt());
        factory.endDictionaryItem();
        factory.endDictionary();
        builder.mergeTo(annotation, factory.takeObject());
    }

    /// Changes one value of the style of the tool, as the tool bar of the application does it
    template<typename Value>
    static void setStyle(const PDFWidgetTool* tool, Value PDFAnnotationStyle::* member, Value value)
    {
        PDFAnnotationStyle style = tool->getStyleManager()->getStyle();
        style.*member = value;
        tool->getStyleManager()->setStyle(style);
    }

    static bool fuzzyCompare(const QPointF& left, const QPointF& right, qreal tolerance = 1.5)
    {
        return std::abs(left.x() - right.x()) <= tolerance && std::abs(left.y() - right.y()) <= tolerance;
    }

    static bool fuzzyCompare(const QRectF& left, const QRectF& right, qreal tolerance = 1.5)
    {
        const bool result = fuzzyCompare(left.topLeft(), right.topLeft(), tolerance) && fuzzyCompare(left.bottomRight(), right.bottomRight(), tolerance);
        if (!result)
        {
            qWarning() << "Rectangles differ:" << left << right;
        }
        return result;
    }
};

/// Page 300 x 300: square A (50, 50, 60, 40), square B (150, 150, 40, 40)
struct TwoSquares
{
    PDFObjectReference page;
    PDFObjectReference first;
    PDFObjectReference second;
    PDFDocument document;

    TwoSquares()
    {
        PDFDocumentBuilder builder;
        page = builder.appendPage(QRectF(0, 0, 300, 300));
        first = builder.createAnnotationSquare(page, QRectF(50, 50, 60, 40), 1.0, Qt::yellow, Qt::black, "First", "Subject", "First contents");
        second = builder.createAnnotationSquare(page, QRectF(150, 150, 40, 40), 1.0, Qt::green, Qt::black, "Second", "Subject", "Second contents");
        document = builder.build();
    }
};

/// Fake storage of the styles (the database of the application)
class FakeStyleStorage : public PDFAnnotationStyleStorage
{
public:
    virtual PDFAnnotationStyle getStyle(const QString& styleId, const PDFAnnotationStyle& defaultStyle) const override
    {
        ++readCount;
        auto it = styles.find(styleId);
        return it != styles.cend() ? it->second : defaultStyle;
    }

    virtual void setStyle(const QString& styleId, const PDFAnnotationStyle& style) override
    {
        ++writeCount;
        styles[styleId] = style;
    }

    std::map<QString, PDFAnnotationStyle> styles;
    mutable int readCount = 0;
    int writeCount = 0;
};

/// Installs the storage of the styles for the lifetime of the guard
struct StyleStorageGuard
{
    explicit StyleStorageGuard(PDFAnnotationStyleStorage* storage) { PDFAnnotationStyleSettings::setStorage(storage); }
    ~StyleStorageGuard() { PDFAnnotationStyleSettings::setStorage(nullptr); }
};

void AnnotationToolsTest::deletionRespectsFlags_data()
{
    QTest::addColumn<int>("flags");
    QTest::addColumn<bool>("deletable");
    QTest::newRow("editable") << 0 << true;
    QTest::newRow("locked") << int(pdf::PDFAnnotation::Locked) << false;
    QTest::newRow("read-only") << int(pdf::PDFAnnotation::ReadOnly) << false;
    QTest::newRow("hidden") << int(pdf::PDFAnnotation::Hidden) << false;
    QTest::newRow("no-view") << int(pdf::PDFAnnotation::NoView) << false;
}

void AnnotationToolsTest::deletionRespectsFlags()
{
    QFETCH(int, flags);
    QFETCH(bool, deletable);
    pdf::PDFDocumentBuilder builder;
    const auto page = builder.appendPage(QRectF(0, 0, 200, 200));
    const auto annotation = builder.createAnnotationHighlight(page, QRectF(50, 50, 40, 20), Qt::yellow);
    pdf::PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem("F");
    factory << pdf::PDFInteger(flags);
    factory.endDictionaryItem();
    factory.endDictionary();
    builder.mergeTo(annotation, factory.takeObject());
    AnnotationFixture fixture(builder.build());

    auto* proxy = fixture.widget.getDrawWidgetProxy();
    const auto snapshot = proxy->getSnapshot();
    QVERIFY(!snapshot.items.empty());
    const QPoint position = snapshot.items.front().pageToDeviceMatrix.map(QPointF(70, 60)).toPoint();
    QCOMPARE(proxy->getPageUnderPoint(position, nullptr), pdf::PDFInteger(0));
    QSignalSpy toolChanges(&fixture.tools, &pdf::PDFToolManager::documentModified);
    pdf::PDFDeleteAnnotationTool tool(proxy, &fixture.tools, nullptr);
    tool.setDocument(pdf::PDFModifiedDocument(&fixture.document, nullptr));
    tool.setActive(true);
    QMouseEvent press(QEvent::MouseButtonPress, position, position, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QMouseEvent release(QEvent::MouseButtonRelease, position, position, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    tool.mousePressEvent(&fixture.widget, &press);
    tool.mouseReleaseEvent(&fixture.widget, &release);
    tool.setActive(false);
    QCOMPARE(toolChanges.count(), deletable ? 1 : 0);

    // The Delete shortcut must enforce the same restrictions as the eraser.
    auto& pageAnnotations = fixture.annotations.getPageAnnotations(0);
    QVERIFY(!pageAnnotations.annotations.empty());
    pageAnnotations.annotations.front().isHovered = true;
    QSignalSpy keyChanges(&fixture.annotations, &pdf::PDFWidgetAnnotationManager::documentModified);
    QKeyEvent key(QEvent::KeyPress, Qt::Key_Delete, Qt::NoModifier);
    fixture.annotations.keyPressEvent(&fixture.widget, &key);
    QCOMPARE(keyChanges.count(), deletable ? 1 : 0);
}

void AnnotationToolsTest::activationOfTools()
{
    // The application activates every tool by the tool manager
    QTest::failOnWarning(QRegularExpression("QObject::connect"));
    TwoSquares squares;
    ToolsFixture fixture(squares.document);
    PDFDrawWidgetProxy* proxy = fixture.proxy();
    PDFToolManager* tools = &fixture.tools;

    std::vector<PDFWidgetTool*> createdTools;
    createdTools.push_back(fixture.addTool(new PDFCreateStickyNoteTool(proxy, tools, tools)));
    createdTools.push_back(fixture.addTool(new PDFCreateHyperlinkTool(proxy, tools, tools)));
    createdTools.push_back(fixture.addTool(new PDFCreateLineTypeTool(proxy, tools, PDFCreateLineTypeTool::Type::Line, tools)));
    createdTools.push_back(fixture.addTool(new PDFCreateLineTypeTool(proxy, tools, PDFCreateLineTypeTool::Type::PolyLine, tools)));
    createdTools.push_back(fixture.addTool(new PDFCreateLineTypeTool(proxy, tools, PDFCreateLineTypeTool::Type::Polygon, tools)));
    createdTools.push_back(fixture.addTool(new PDFCreateLineTypeTool(proxy, tools, PDFCreateLineTypeTool::Type::Rectangle, tools)));
    createdTools.push_back(fixture.addTool(new PDFCreateEllipseTool(proxy, tools, tools)));
    createdTools.push_back(fixture.addTool(new PDFCreateFreehandCurveTool(proxy, tools, tools)));
    createdTools.push_back(fixture.addTool(new PDFCreateStampTool(proxy, tools, tools)));
    createdTools.push_back(fixture.addTool(new PDFDeleteAnnotationTool(proxy, tools, tools)));

    QSignalSpy activeToolChanges(tools, &PDFToolManager::activeToolChanged);
    for (PDFWidgetTool* tool : createdTools)
    {
        tools->setActiveTool(tool);
        QCOMPARE(tools->getActiveTool(), tool);
        QVERIFY(tool->isActive());

        // A switch to the next tool and Escape turn the tool off
        fixture.key(Qt::Key_Escape);
        QVERIFY(!tool->isActive());
        QCOMPARE(tools->getActiveTool(), nullptr);
    }
    QCOMPARE(activeToolChanges.count(), int(createdTools.size()) * 2);
    QCOMPARE(fixture.modificationCount, 0);
}

void AnnotationToolsTest::variantSetters()
{
    FakeStyleStorage storage;
    StyleStorageGuard storageGuard(&storage);
    TwoSquares squares;
    ToolsFixture fixture(squares.document);
    PDFDrawWidgetProxy* proxy = fixture.proxy();
    PDFToolManager* tools = &fixture.tools;

    // Sticky note
    PDFCreateStickyNoteTool* sticky = fixture.addTool(new PDFCreateStickyNoteTool(proxy, tools, tools));
    QCOMPARE(sticky->getIcon(), TextAnnotationIcon::Comment);
    sticky->setIcon(TextAnnotationIcon::Key);
    QCOMPARE(sticky->getIcon(), TextAnnotationIcon::Key);
    sticky->setIcon(static_cast<TextAnnotationIcon>(99));
    QCOMPARE(sticky->getIcon(), TextAnnotationIcon::Key);
    sticky->setIcon(static_cast<TextAnnotationIcon>(-1));
    QCOMPARE(sticky->getIcon(), TextAnnotationIcon::Key);
    QVERIFY(!sticky->getStyleManager());

    // Stamp
    PDFCreateStampTool* stamp = fixture.addTool(new PDFCreateStampTool(proxy, tools, tools));
    stamp->setStamp(Stamp::Draft);
    QCOMPARE(stamp->getStamp(), Stamp::Draft);
    stamp->setStamp(Stamp::TopSecret);
    QCOMPARE(stamp->getStamp(), Stamp::TopSecret);
    stamp->setStamp(static_cast<Stamp>(100));
    QCOMPARE(stamp->getStamp(), Stamp::TopSecret);
    stamp->setStamp(static_cast<Stamp>(-3));
    QCOMPARE(stamp->getStamp(), Stamp::TopSecret);
    QVERIFY(!stamp->getStyleManager());

    // Tools with a style
    PDFCreateLineTypeTool* polygon = fixture.addTool(new PDFCreateLineTypeTool(proxy, tools, PDFCreateLineTypeTool::Type::Polygon, tools));
    QCOMPARE(polygon->getType(), PDFCreateLineTypeTool::Type::Polygon);
    QVERIFY(polygon->getStyleManager());
    QVERIFY(fixture.addTool(new PDFCreateEllipseTool(proxy, tools, tools))->getStyleManager());
    QVERIFY(fixture.addTool(new PDFCreateFreehandCurveTool(proxy, tools, tools))->getStyleManager());
    QVERIFY(!fixture.addTool(new PDFCreateHyperlinkTool(proxy, tools, tools))->getStyleManager());
    QVERIFY(!fixture.addTool(new PDFDeleteAnnotationTool(proxy, tools, tools))->getStyleManager());

    // The stamp and the icon are used by the created annotations
    tools->setActiveTool(stamp);
    fixture.click(fixture.device(QPointF(240, 60)));
    QCOMPARE(fixture.modificationCount, 1);
    const PDFAnnotationPtr createdStamp = PDFAnnotation::parse(&fixture.document->getStorage(), fixture.pageAnnotations().back());
    QVERIFY(createdStamp);
    QCOMPARE(createdStamp->getType(), AnnotationType::Stamp);
    QCOMPARE(static_cast<const PDFStampAnnotation*>(createdStamp.data())->getStamp(), Stamp::TopSecret);
}

void AnnotationToolsTest::freeTextStyleBounds()
{
    // The rule of the text box style for its storage and for the properties of an
    // annotation: a family longer than the limit of a PDF name (127) is Helvetica, not
    // a cut family; more horizontal alignments (left and right) are left
    std::vector<PDFFreeTextStyle> styles(11);
    styles[0].fontFamily = QString(200, QChar('A'));
    styles[1].fontFamily = QString(128, QChar('B'));
    styles[2].fontFamily = QString(127, QChar('C'));
    styles[3].fontFamily = QStringLiteral(" Ari") + QChar(u'\0') + QStringLiteral("al ");
    styles[4].textAlignment = TextAlignment(Qt::AlignLeft | Qt::AlignRight);
    styles[5].textAlignment = TextAlignment(Qt::AlignHCenter | Qt::AlignRight | Qt::AlignBottom);
    styles[6].textAlignment = TextAlignment(Qt::AlignJustify);
    styles[7].fontSize = -std::numeric_limits<PDFReal>::infinity();
    styles[7].textColor = QColor::fromCmykF(0.0, 1.0, 0.0, 0.0);
    styles[8].fontFamily = QString();
    styles[8].fontSize = std::numeric_limits<PDFReal>::quiet_NaN();
    styles[8].textColor = QColor();
    styles[8].textAlignment = TextAlignment(Qt::AlignBottom);
    styles[9].fontSize = 1000.0;
    styles[9].textColor = Qt::darkGreen;
    styles[9].textAlignment = TextAlignment(Qt::AlignRight | Qt::AlignVCenter);
    styles[10].fontFamily = QStringLiteral("  Arial  ");
    styles[10].fontSize = 0.01;

    std::vector<PDFFreeTextStyle> bounded;
    for (const PDFFreeTextStyle& hostile : styles)
    {
        PDFAnnotationProperties properties;
        properties.freeTextStyle = hostile;
        const PDFFreeTextStyle style = PDFAnnotationPropertyEditor::boundFreeTextStyle(hostile);
        const PDFFreeTextStyle propertiesStyle = PDFAnnotationPropertyEditor::bound(properties).freeTextStyle;
        QCOMPARE(style.fontFamily, propertiesStyle.fontFamily);
        QCOMPARE(style.fontSize, propertiesStyle.fontSize);
        QCOMPARE(style.textColor, propertiesStyle.textColor);
        QCOMPARE(style.textAlignment, propertiesStyle.textAlignment);
        QCOMPARE(PDFAnnotationPropertyEditor::boundFreeTextStyle(style).fontFamily, style.fontFamily);
        bounded.push_back(style);
    }
    QCOMPARE(bounded[0].fontFamily, QStringLiteral("Helvetica"));
    QCOMPARE(bounded[1].fontFamily, QStringLiteral("Helvetica"));
    QCOMPARE(bounded[2].fontFamily, QString(127, QChar('C')));
    QCOMPARE(bounded[3].fontFamily, QStringLiteral("Arial"));
    QCOMPARE(bounded[4].textAlignment, TextAlignment(Qt::AlignTop | Qt::AlignLeft));
    QCOMPARE(bounded[5].textAlignment, TextAlignment(Qt::AlignTop | Qt::AlignLeft));
    QCOMPARE(bounded[6].textAlignment, TextAlignment(Qt::AlignTop | Qt::AlignLeft));
    QCOMPARE(bounded[7].fontSize, 10.0);
    QCOMPARE(bounded[7].textColor.spec(), QColor::Rgb);
    QCOMPARE(bounded[8].fontFamily, QStringLiteral("Helvetica"));
    QCOMPARE(bounded[8].fontSize, 10.0);
    QCOMPARE(bounded[8].textColor, QColor(Qt::black));
    QCOMPARE(bounded[8].textAlignment, TextAlignment(Qt::AlignTop | Qt::AlignLeft));
    QCOMPARE(bounded[9].fontSize, 512.0);
    QCOMPARE(bounded[9].textColor, QColor(Qt::darkGreen));
    QCOMPARE(bounded[9].textAlignment, TextAlignment(Qt::AlignTop | Qt::AlignRight));
    QCOMPARE(bounded[10].fontFamily, QStringLiteral("Arial"));
    QCOMPARE(bounded[10].fontSize, 1.0);
}

void AnnotationToolsTest::styleStorageInterface()
{
    PDFAnnotationStyle style;
    style.strokeColor = Qt::blue;
    style.fillColor = Qt::green;
    style.penWidth = 3.0;

    PDFAnnotationStyle defaultStyle;
    defaultStyle.strokeColor = Qt::red;
    defaultStyle.penWidth = 2.0;

    FakeStyleStorage storage;
    {
        StyleStorageGuard storageGuard(&storage);
        QCOMPARE(PDFAnnotationStyleSettings::getStorage(), static_cast<PDFAnnotationStyleStorage*>(&storage));

        PDFAnnotationStyleSettings::setStyle(PDFAnnotationStyleSettings::STYLE_SHAPE, style);
        QCOMPARE(storage.writeCount, 1);
        QVERIFY(storage.styles[PDFAnnotationStyleSettings::STYLE_SHAPE] == style);
        QVERIFY(PDFAnnotationStyleSettings::getStyle(PDFAnnotationStyleSettings::STYLE_SHAPE, defaultStyle) == style);
        QVERIFY(PDFAnnotationStyleSettings::getStyle("Missing", defaultStyle) == defaultStyle);

        // Values of the storage are untrusted - they are bounded
        PDFAnnotationStyle hostile;
        hostile.strokeColor = QColor();
        hostile.fillColor = QColor(1, 2, 3, 4);
        hostile.penWidth = std::numeric_limits<PDFReal>::quiet_NaN();
        storage.styles["Hostile"] = hostile;
        PDFAnnotationStyle bounded = PDFAnnotationStyleSettings::getStyle("Hostile", defaultStyle);
        QCOMPARE(bounded.strokeColor, QColor(Qt::red));
        QCOMPARE(bounded.fillColor, QColor(1, 2, 3));
        QCOMPARE(bounded.penWidth, 2.0);

        storage.styles["Hostile"].penWidth = 1e9;
        storage.styles["Hostile"].strokeColor = QColor(10, 20, 30, 0);
        bounded = PDFAnnotationStyleSettings::getStyle("Hostile", defaultStyle);
        QCOMPARE(bounded.penWidth, PDFAnnotationStyleSettings::MAXIMUM_PEN_WIDTH);
        QCOMPARE(bounded.strokeColor, QColor(10, 20, 30));
        storage.styles["Hostile"].penWidth = -5.0;
        QCOMPARE(PDFAnnotationStyleSettings::getStyle("Hostile", defaultStyle).penWidth, 0.0);
        storage.styles["Hostile"].penWidth = std::numeric_limits<PDFReal>::infinity();
        QCOMPARE(PDFAnnotationStyleSettings::getStyle("Hostile", defaultStyle).penWidth, 2.0);
        storage.styles["Hostile"].fillColor = QColor();
        QVERIFY(!PDFAnnotationStyleSettings::getStyle("Hostile", defaultStyle).fillColor.isValid());

        // A tool reads and writes the installed storage
        TwoSquares squares;
        ToolsFixture fixture(squares.document);
        PDFCreateLineTypeTool* line = fixture.addTool(new PDFCreateLineTypeTool(fixture.proxy(), &fixture.tools, PDFCreateLineTypeTool::Type::Line, &fixture.tools));
        QCOMPARE(line->getStyleManager()->getStyle().strokeColor, QColor(Qt::blue));
        QCOMPARE(line->getStyleManager()->getStyle().penWidth, 3.0);
        AnnotationToolsTestHelper::setStyle(line, &PDFAnnotationStyle::strokeColor, QColor(Qt::magenta));
        QCOMPARE(storage.styles[PDFAnnotationStyleSettings::STYLE_SHAPE].strokeColor, QColor(Qt::magenta));

        // A change of another instance - the application reloads the style
        storage.styles[PDFAnnotationStyleSettings::STYLE_SHAPE].strokeColor = Qt::cyan;
        QSignalSpy styleChanges(line->getStyleManager(), &PDFAnnotationStyleManager::styleChanged);
        line->getStyleManager()->reloadStyle();
        QCOMPARE(styleChanges.count(), 1);
        QCOMPARE(line->getStyleManager()->getStyle().strokeColor, QColor(Qt::cyan));

        // A style of the application is bounded too
        line->getStyleManager()->setStyle(hostile);
        QCOMPARE(line->getStyleManager()->getStyle().strokeColor, QColor(Qt::red));
        QCOMPARE(line->getStyleManager()->getStyle().penWidth, 1.0);

        // The tool shares the style with another shape tool
        PDFCreateEllipseTool* ellipse = fixture.addTool(new PDFCreateEllipseTool(fixture.proxy(), &fixture.tools, &fixture.tools));
        fixture.tools.setActiveTool(ellipse);
        QCOMPARE(ellipse->getStyleManager()->getStyle().strokeColor, QColor(Qt::red));
        fixture.tools.setActiveTool(nullptr);
    }

    // Without a storage nothing is stored, every style is its default
    QVERIFY(!PDFAnnotationStyleSettings::getStorage());
    PDFAnnotationStyleSettings::setStyle(PDFAnnotationStyleSettings::STYLE_SHAPE, style);
    QCOMPARE(storage.writeCount, 3);
    QVERIFY(PDFAnnotationStyleSettings::getStyle(PDFAnnotationStyleSettings::STYLE_SHAPE, defaultStyle) == defaultStyle);
}

void AnnotationToolsTest::creationRequests()
{
    using Request = PDFAnnotationCreationRequest;

    TwoSquares squares;
    ToolsFixture fixture(squares.document);
    PDFDrawWidgetProxy* proxy = fixture.proxy();
    PDFToolManager* tools = &fixture.tools;
    QSignalSpy requests(tools, &PDFToolManager::annotationCreationRequested);

    // Sticky note - the point and the icon
    PDFCreateStickyNoteTool* sticky = fixture.addTool(new PDFCreateStickyNoteTool(proxy, tools, tools));
    sticky->setIcon(TextAnnotationIcon::Help);
    tools->setActiveTool(sticky);
    fixture.click(fixture.device(QPointF(230, 80)));
    QCOMPARE(requests.count(), 1);
    Request request = requests.at(0).at(0).value<Request>();
    QCOMPARE(request.kind, Request::Kind::StickyNote);
    QCOMPARE(request.pageIndex, PDFInteger(0));
    QCOMPARE(request.pageReference, squares.page);
    QVERIFY(AnnotationToolsTestHelper::fuzzyCompare(request.point, QPointF(230, 80)));
    QCOMPARE(request.icon, TextAnnotationIcon::Help);
    QVERIFY(sticky->isActive());

    // Hyperlink - the rectangle
    PDFCreateHyperlinkTool* hyperlink = fixture.addTool(new PDFCreateHyperlinkTool(proxy, tools, tools));
    tools->setActiveTool(hyperlink);
    QVERIFY(!sticky->isActive());
    fixture.click(fixture.device(QPointF(20, 200)));
    fixture.click(fixture.device(QPointF(120, 260)));
    QCOMPARE(requests.count(), 2);
    request = requests.at(1).at(0).value<Request>();
    QCOMPARE(request.kind, Request::Kind::Hyperlink);
    QCOMPARE(request.pageReference, squares.page);
    QVERIFY(AnnotationToolsTestHelper::fuzzyCompare(request.rectangle, QRectF(QPointF(20, 200), QPointF(120, 260))));

    // An empty rectangle asks for nothing, the tool stays active
    fixture.click(fixture.device(QPointF(60, 220)));
    fixture.click(fixture.device(QPointF(60, 220)));
    QCOMPARE(requests.count(), 2);
    QVERIFY(hyperlink->isActive());
    tools->setActiveTool(nullptr);

    // Nothing has been created - the application creates the annotations
    QCOMPARE(fixture.modificationCount, 0);

    // The tool is deleted later by the receiver of its request
    QObject::connect(tools, &PDFToolManager::annotationCreationRequested, sticky, &QObject::deleteLater);
    QPointer<PDFCreateStickyNoteTool> stickyGuard(sticky);
    tools->setActiveTool(sticky);
    fixture.click(fixture.device(QPointF(230, 120)));
    QCOMPARE(requests.count(), 3);
    QTRY_VERIFY(stickyGuard.isNull());
}

void AnnotationToolsTest::managerRequests()
{
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 300, 300));
    const PDFObjectReference first = builder.createAnnotationSquare(page, QRectF(50, 50, 60, 40), 1.0, Qt::yellow, Qt::black, "First", "Subject", "First contents");
    const PDFObjectReference second = builder.createAnnotationSquare(page, QRectF(150, 150, 40, 40), 1.0, Qt::green, Qt::black, "Second", "Subject", "Second contents");
    ToolsFixture fixture(builder.build());
    PDFWidgetAnnotationManager& annotations = fixture.annotations;

    QSignalSpy menus(&annotations, &PDFWidgetAnnotationManager::menuRequested);
    QSignalSpy popups(&annotations, &PDFWidgetAnnotationManager::popupRequested);
    QSignalSpy properties(&annotations, &PDFWidgetAnnotationManager::propertiesRequested);

    // Right click - the annotation is selected and the application shows the menu
    const QPoint firstPosition = fixture.device(QPointF(80, 70));
    fixture.rightClick(firstPosition);
    QCOMPARE(menus.count(), 1);
    PDFAnnotationMenuRequest request = menus.at(0).at(0).value<PDFAnnotationMenuRequest>();
    QCOMPARE(request.kind, PDFAnnotationMenuRequest::Kind::Selection);
    QCOMPARE(request.annotation, first);
    QCOMPARE(request.pageReference, page);
    QCOMPARE(request.selection, std::vector<PDFObjectReference>({ first }));
    QVERIFY(request.widgetPosition.has_value());
    QCOMPARE(*request.widgetPosition, firstPosition);
    QCOMPARE(request.globalPosition, fixture.widget.mapToGlobal(firstPosition));
    QCOMPARE(request.pageIndex, PDFInteger(0));
    QVERIFY(AnnotationToolsTestHelper::fuzzyCompare(request.pagePosition, QPointF(80, 70)));
    QCOMPARE(request.annotationsUnderCursor, std::vector<PDFObjectReference>({ first }));
    QVERIFY(request.isModificationAllowed);
    QVERIFY(annotations.isAnnotationSelected(first));

    // F2 / Enter - the properties (also of a read only manager)
    QVERIFY(fixture.annotationKey(Qt::Key_F2));
    QCOMPARE(properties.count(), 1);
    QCOMPARE(properties.at(0).at(0).value<PDFObjectReference>(), first);
    annotations.setReadOnly(true);
    QVERIFY(fixture.annotationKey(Qt::Key_Return));
    QCOMPARE(properties.count(), 2);
    annotations.setReadOnly(false);

    // Menu key - the menu without a position in the widget
    QVERIFY(fixture.annotationKey(Qt::Key_Menu));
    QCOMPARE(menus.count(), 2);
    request = menus.at(1).at(0).value<PDFAnnotationMenuRequest>();
    QCOMPARE(request.kind, PDFAnnotationMenuRequest::Kind::Selection);
    QVERIFY(!request.widgetPosition.has_value());
    QCOMPARE(request.annotation, first);

    // Double click - the popup window of the markup annotation
    fixture.doubleClick(fixture.device(QPointF(170, 170)));
    QCOMPARE(popups.count(), 1);
    QCOMPARE(popups.at(0).at(0).value<PDFObjectReference>(), second);
    QCOMPARE(popups.at(0).at(1).value<PDFObjectReference>(), page);

    QCOMPARE(menus.count(), 2);
    QCOMPARE(fixture.modificationCount, 0);

    // An empty place of a page - the menu of the selection, while something can be selected
    QApplication::clipboard()->clear();
    annotations.clearSelection();
    QCOMPARE(annotations.getMenuRequest(fixture.device(QPointF(280, 280))).kind, PDFAnnotationMenuRequest::Kind::Selection);
}

void AnnotationToolsTest::menuRequestContext()
{
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 300, 300));
    const PDFObjectReference polygon = builder.createAnnotationPolygon(page, { QPointF(40, 40), QPointF(140, 40), QPointF(140, 140), QPointF(40, 140) }, 1.0, Qt::yellow, Qt::black, "Polygon", "Subject", "Contents");
    const PDFObjectReference lower = builder.createAnnotationSquare(page, QRectF(180, 180, 60, 60), 1.0, Qt::yellow, Qt::black, "Lower", "Subject", "Contents");
    const PDFObjectReference upper = builder.createAnnotationSquare(page, QRectF(200, 200, 60, 60), 1.0, Qt::green, Qt::black, "Upper", "Subject", "Contents");
    const PDFObjectReference freeText = builder.createAnnotationFreeText(page, QRectF(180, 20, 100, 40), "Free text", "Subject", "Contents", PDFFreeTextStyle(), false);
    ToolsFixture fixture(builder.build());
    PDFWidgetAnnotationManager& annotations = fixture.annotations;
    QSignalSpy menus(&annotations, &PDFWidgetAnnotationManager::menuRequested);
    QApplication::clipboard()->clear();

    // Overlapping annotations, the topmost is not selected - a choice, the selection is not changed
    const QPoint overlap = fixture.device(QPointF(220, 220));
    fixture.rightClick(overlap);
    QCOMPARE(menus.count(), 1);
    PDFAnnotationMenuRequest request = menus.at(0).at(0).value<PDFAnnotationMenuRequest>();
    QCOMPARE(request.kind, PDFAnnotationMenuRequest::Kind::Overlap);
    QCOMPARE(request.annotationsUnderCursor, std::vector<PDFObjectReference>({ upper, lower }));
    QCOMPARE(request.annotation, upper);
    QCOMPARE(request.pageReference, page);
    QVERIFY(!annotations.hasSelection());
    QCOMPARE(annotations.getMenuRequest(overlap).kind, PDFAnnotationMenuRequest::Kind::Overlap);
    QVERIFY(!annotations.hasSelection());

    // The topmost one selected - the menu of the selection
    annotations.setSelectedAnnotations({ upper });
    fixture.rightClick(overlap);
    QCOMPARE(menus.count(), 2);
    request = menus.at(1).at(0).value<PDFAnnotationMenuRequest>();
    QCOMPARE(request.kind, PDFAnnotationMenuRequest::Kind::Selection);
    QCOMPARE(request.annotation, upper);

    // Several selected annotations - no single annotation
    annotations.setSelectedAnnotations({ upper, lower });
    request = annotations.getMenuRequest(overlap);
    QCOMPARE(request.kind, PDFAnnotationMenuRequest::Kind::Selection);
    QVERIFY(!request.annotation.isValid());
    QCOMPARE(request.selection.size(), size_t(2));

    // A vertex of the selected polygon (it can be removed, the polygon has four of them)
    annotations.setSelectedAnnotations({ polygon });
    fixture.rightClick(fixture.device(QPointF(140, 140)));
    request = menus.at(menus.count() - 1).at(0).value<PDFAnnotationMenuRequest>();
    QCOMPARE(request.kind, PDFAnnotationMenuRequest::Kind::Selection);
    QCOMPARE(request.pointAnnotation, polygon);
    QCOMPARE(request.removablePoint, 2);
    QCOMPARE(request.insertSegment, -1);

    // A segment of the polygon - a point can be inserted
    request = annotations.getMenuRequest(fixture.device(QPointF(90, 140)));
    QCOMPARE(request.pointAnnotation, polygon);
    QCOMPARE(request.removablePoint, -1);
    QCOMPARE(request.insertSegment, 2);
    QVERIFY(AnnotationToolsTestHelper::fuzzyCompare(request.insertPosition, QPointF(90, 140)));
    QVERIFY(!request.canPaste);

    // The clipboard with annotations
    annotations.copySelectedAnnotations();
    QVERIFY(annotations.getMenuRequest(fixture.device(QPointF(90, 90))).canPaste);

    // Callout line of a free text can be added
    annotations.setSelectedAnnotations({ freeText });
    request = annotations.getMenuRequest(fixture.device(QPointF(150, 200)));
    QCOMPARE(request.annotation, freeText);
    QVERIFY(request.canAddCalloutLine);
    QVERIFY(!request.canRemoveCalloutLine);
    QVERIFY(AnnotationToolsTestHelper::fuzzyCompare(request.calloutTip, QPointF(150, 200)));
    QVERIFY(annotations.addAnnotationCalloutLine(freeText, request.calloutTip));
    annotations.setSelectedAnnotations({ freeText });
    request = annotations.getMenuRequest(fixture.device(QPointF(150, 200)));
    QVERIFY(request.canRemoveCalloutLine);
    QVERIFY(!request.canAddCalloutLine);

    // A read only manager says, that the document does not allow changes
    annotations.setReadOnly(true);
    request = annotations.getMenuRequest(fixture.device(QPointF(150, 200)));
    QVERIFY(!request.isModificationAllowed);
    QVERIFY(!request.canPaste);
    QVERIFY(!request.canRemoveCalloutLine);
}

void AnnotationToolsTest::readOnlyManager()
{
    TwoSquares squares;
    ToolsFixture fixture(squares.document);
    PDFWidgetAnnotationManager& annotations = fixture.annotations;
    QApplication::clipboard()->clear();

    // Handles and markers of an editable selection
    annotations.setSelectedAnnotations({ squares.first });
    const int editablePixels = ToolsFixture::countDrawn(fixture.drawMarkers());
    annotations.clearSelection();

    QVERIFY(!annotations.isReadOnly());
    QSignalSpy selectionChanges(&annotations, &PDFWidgetAnnotationManager::selectionChanged);
    annotations.setReadOnly(true);
    QVERIFY(annotations.isReadOnly());
    QVERIFY(!annotations.isModificationAllowed());

    // The selection works
    fixture.click(fixture.device(QPointF(80, 70)));
    QVERIFY(annotations.isAnnotationSelected(squares.first));
    QVERIFY(selectionChanges.count() > 0);

    // Every change is refused
    fixture.annotationKey(Qt::Key_Delete);
    fixture.annotationKey(Qt::Key_Right);
    annotations.deleteSelectedAnnotations();
    annotations.cutSelectedAnnotations();
    annotations.setSelectedAnnotationsColor(Qt::blue);
    annotations.setSelectedAnnotationsFillColor(Qt::blue);
    annotations.rotateSelectedAnnotations(90.0);
    QVERIFY(!annotations.setAnnotationsHidden({ squares.first }, true));
    QVERIFY(!annotations.deleteAnnotations({ squares.first }));
    QCOMPARE(fixture.modificationCount, 0);

    // The copy works, the paste does not
    annotations.copySelectedAnnotations();
    const QMimeData* mimeData = QApplication::clipboard()->mimeData();
    QVERIFY(mimeData && mimeData->hasFormat(PDFAnnotationManipulator::getMimeType()));
    QVERIFY(!annotations.canPasteAnnotations());
    annotations.pasteAnnotations(std::nullopt);
    QCOMPARE(fixture.modificationCount, 0);

    // The handles are not shown
    const int readOnlyPixels = ToolsFixture::countDrawn(fixture.drawMarkers());
    QVERIFY(readOnlyPixels > 0);
    QVERIFY(readOnlyPixels < editablePixels);

    // Editable again
    annotations.setReadOnly(false);
    QVERIFY(annotations.isModificationAllowed());
    QVERIFY(ToolsFixture::countDrawn(fixture.drawMarkers()) > readOnlyPixels);
    QVERIFY(fixture.annotationKey(Qt::Key_Delete));
    QCOMPARE(fixture.modificationCount, 1);
}

void AnnotationToolsTest::fillAndHidden()
{
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 300, 300));
    const PDFObjectReference square = builder.createAnnotationSquare(page, QRectF(50, 50, 60, 40), 1.0, Qt::yellow, Qt::black, "Square", "Subject", "Contents");
    const PDFObjectReference note = builder.createAnnotationText(page, QRectF(200, 200, 20, 20), TextAnnotationIcon::Note, "Note", "Subject", "Contents", false);
    const PDFObjectReference locked = builder.createAnnotationSquare(page, QRectF(150, 50, 60, 40), 1.0, Qt::yellow, Qt::black, "Locked", "Subject", "Contents");
    AnnotationToolsTestHelper::setFlags(builder, locked, PDFAnnotation::Locked);
    ToolsFixture fixture(builder.build());
    PDFWidgetAnnotationManager& annotations = fixture.annotations;
    const PDFObject lockedFill = fixture.entry(locked, "IC");

    // Fill color - only the annotations with a fill, one step
    annotations.setSelectedAnnotations({ square, note, locked });
    annotations.setSelectedAnnotationsFillColor(QColor(Qt::blue));
    QCOMPARE(fixture.modificationCount, 1);
    PDFDocumentDataLoaderDecorator loader(fixture.document.data());
    QCOMPARE(loader.readNumberArray(fixture.entry(square, "IC")), std::vector<PDFReal>({ 0.0, 0.0, 1.0 }));
    QVERIFY(fixture.entry(note, "IC").isNull());
    QCOMPARE(fixture.entry(locked, "IC"), lockedFill);

    // Invalid color - no fill
    annotations.setSelectedAnnotationsFillColor(QColor());
    QCOMPARE(fixture.modificationCount, 2);
    QVERIFY(fixture.entry(square, "IC").isNull());

    // Hidden - one step, locked and duplicate annotations skipped
    QVERIFY(annotations.setAnnotationsHidden({ square, locked, square }, true));
    QCOMPARE(fixture.modificationCount, 3);
    QVERIFY(fixture.flags(square).testFlag(PDFAnnotation::Hidden));
    QVERIFY(!fixture.flags(locked).testFlag(PDFAnnotation::Hidden));
    QVERIFY(fixture.flags(locked).testFlag(PDFAnnotation::Locked));

    // Nothing to change - no step
    QVERIFY(!annotations.setAnnotationsHidden({ square }, true));
    QVERIFY(!annotations.setAnnotationsHidden({ PDFObjectReference(9999, 0) }, true));
    QVERIFY(!annotations.setAnnotationsHidden({}, true));
    QCOMPARE(fixture.modificationCount, 3);

    // A hidden annotation cannot be selected on the page, it is shown again
    annotations.setSelectedAnnotations({ square });
    QVERIFY(!annotations.hasSelection());
    QVERIFY(annotations.setAnnotationsHidden({ square }, false));
    QCOMPARE(fixture.modificationCount, 4);
    QVERIFY(!fixture.flags(square).testFlag(PDFAnnotation::Hidden));
    annotations.setSelectedAnnotations({ square });
    QVERIFY(annotations.isAnnotationSelected(square));
}

void AnnotationToolsTest::deleteAnnotationsOneStep()
{
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 300, 300));
    const PDFObjectReference first = builder.createAnnotationSquare(page, QRectF(10, 10, 30, 30), 1.0, Qt::yellow, Qt::black, "1", "Subject", "Contents");
    const PDFObjectReference second = builder.createAnnotationSquare(page, QRectF(60, 10, 30, 30), 1.0, Qt::yellow, Qt::black, "2", "Subject", "Contents");
    const PDFObjectReference hidden = builder.createAnnotationSquare(page, QRectF(110, 10, 30, 30), 1.0, Qt::yellow, Qt::black, "3", "Subject", "Contents");
    const PDFObjectReference locked = builder.createAnnotationSquare(page, QRectF(160, 10, 30, 30), 1.0, Qt::yellow, Qt::black, "4", "Subject", "Contents");
    AnnotationToolsTestHelper::setFlags(builder, hidden, PDFAnnotation::Hidden);
    AnnotationToolsTestHelper::setFlags(builder, locked, PDFAnnotation::Locked);
    ToolsFixture fixture(builder.build());

    QVERIFY(!fixture.annotations.deleteAnnotations({}));
    QVERIFY(!fixture.annotations.deleteAnnotations({ locked }));
    QCOMPARE(fixture.modificationCount, 0);

    // A hidden annotation (from the list of the Notes) is deleted too
    QVERIFY(fixture.annotations.deleteAnnotations({ first, second, hidden, locked, first, PDFObjectReference(9999, 0) }));
    QCOMPARE(fixture.modificationCount, 1);

    const std::vector<PDFObjectReference> remaining = fixture.pageAnnotations();
    for (const PDFObjectReference& deleted : { first, second, hidden })
    {
        QVERIFY(std::find(remaining.cbegin(), remaining.cend(), deleted) == remaining.cend());
    }
    QVERIFY(std::find(remaining.cbegin(), remaining.cend(), locked) != remaining.cend());
}

void AnnotationToolsTest::viewColorsSelection()
{
    // The defaults of a view, which sets only some of the colors
    const PDFViewColors defaults = PDFViewColors::getDefaultColors();
    const PDFViewColors constructed;
    for (const PDFViewColors& colors : { defaults, constructed })
    {
        QCOMPARE(colors.annotationSelection, QColor(0, 120, 215));
        QCOMPARE(colors.annotationHandle, QColor(Qt::white));
        QCOMPARE(colors.annotationPoint, QColor(220, 0, 0));
        QCOMPARE(colors.rubberBand, QColor(0, 120, 215));
        QCOMPARE(colors.snapMarker, QColor(0, 160, 0));
        QVERIFY(colors.lockBadge.isValid());
    }

    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 300, 300));
    const PDFObjectReference polygon = builder.createAnnotationPolygon(page, { QPointF(50, 50), QPointF(150, 50), QPointF(100, 150) }, 1.0, Qt::yellow, Qt::black, "Polygon", "Subject", "Contents");
    ToolsFixture fixture(builder.build());
    PDFDrawWidgetProxy* proxy = fixture.proxy();
    fixture.annotations.setSelectedAnnotations({ polygon });

    // Default colors
    QCOMPARE(proxy->getViewColors(), defaults);
    QImage image = fixture.drawMarkers();
    QVERIFY(ToolsFixture::countColor(image, QColor(0, 120, 215)) > 0);
    QVERIFY(ToolsFixture::countColor(image, QColor(220, 0, 0)) > 0);

    // Colors of the theme
    PDFViewColors colors = PDFViewColors::getDefaultColors();
    colors.annotationSelection = QColor(200, 30, 90);
    colors.annotationPoint = QColor(10, 180, 40);
    colors.annotationHandle = QColor(250, 240, 20);
    colors.rubberBand = QColor(40, 40, 250);
    proxy->setViewColors(colors);
    QCOMPARE(proxy->getViewColors(), colors);
    image = fixture.drawMarkers();
    QVERIFY(ToolsFixture::countColor(image, QColor(200, 30, 90)) > 0);
    QVERIFY(ToolsFixture::countColor(image, QColor(10, 180, 40)) > 0);
    QVERIFY(ToolsFixture::countColor(image, QColor(250, 240, 20)) > 0);
    QCOMPARE(ToolsFixture::countColor(image, QColor(0, 120, 215)), 0);
    QCOMPARE(ToolsFixture::countColor(image, QColor(220, 0, 0)), 0);
    QCOMPARE(ToolsFixture::countColor(image, QColor(40, 40, 250)), 0);

    // Rubber band
    fixture.annotations.clearSelection();
    fixture.moveTo(fixture.device(QPointF(200, 200)), Qt::ControlModifier);
    fixture.mouse(QEvent::MouseButtonPress, fixture.device(QPointF(200, 200)), Qt::LeftButton, Qt::LeftButton, Qt::ControlModifier);
    fixture.mouse(QEvent::MouseMove, fixture.device(QPointF(280, 280)), Qt::NoButton, Qt::LeftButton, Qt::ControlModifier);
    image = fixture.drawMarkers();
    QVERIFY(ToolsFixture::countColor(image, QColor(40, 40, 250)) > 0);
    QVERIFY(fixture.annotationKey(Qt::Key_Escape));

    // Back to the default colors
    proxy->setViewColors(defaults);
    fixture.annotations.setSelectedAnnotations({ polygon });
    image = fixture.drawMarkers();
    QVERIFY(ToolsFixture::countColor(image, QColor(0, 120, 215)) > 0);
    QCOMPARE(ToolsFixture::countColor(image, QColor(200, 30, 90)), 0);
}

void AnnotationToolsTest::lockBadge()
{
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 300, 300));
    const PDFObjectReference square = builder.createAnnotationSquare(page, QRectF(50, 150, 60, 40), 1.0, Qt::yellow, Qt::black, "Square", "Subject", "Contents");
    const PDFObjectReference locked = builder.createAnnotationSquare(page, QRectF(150, 150, 60, 40), 1.0, Qt::yellow, Qt::black, "Locked", "Subject", "Contents");
    const PDFObjectReference readOnly = builder.createAnnotationSquare(page, QRectF(150, 50, 60, 40), 1.0, Qt::yellow, Qt::black, "Read only", "Subject", "Contents");
    AnnotationToolsTestHelper::setFlags(builder, locked, PDFAnnotation::Locked);
    AnnotationToolsTestHelper::setFlags(builder, readOnly, PDFAnnotation::ReadOnly);
    ToolsFixture fixture(builder.build());
    const QColor badge(255, 0, 255);

    // The badge has the colors of the view
    PDFViewColors colors = PDFViewColors::getDefaultColors();
    colors.lockBadge = badge;
    fixture.proxy()->setViewColors(colors);
    fixture.annotations.setSelectedAnnotations({ locked });
    QVERIFY(ToolsFixture::countColor(fixture.drawMarkers(), badge) > 20);

    fixture.annotations.setSelectedAnnotations({ readOnly });
    QVERIFY(ToolsFixture::countColor(fixture.drawMarkers(), badge) > 20);

    // An annotation, which is not locked, has no badge - not even in the read only mode
    fixture.annotations.setSelectedAnnotations({ square });
    QCOMPARE(ToolsFixture::countColor(fixture.drawMarkers(), badge), 0);
    fixture.annotations.setReadOnly(true);
    QCOMPARE(ToolsFixture::countColor(fixture.drawMarkers(), badge), 0);

    // Hovered locked annotation
    fixture.annotations.clearSelection();
    fixture.moveTo(fixture.device(QPointF(180, 170)));
    QVERIFY(ToolsFixture::countColor(fixture.drawMarkers(), badge) > 20);
}

void AnnotationToolsTest::selectionLook()
{
    // The look of the design (Figma 1015:17319, 1017:17699, 1018:18079, 1018:18584, 1026:21979)
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 300, 300));
    const PDFObjectReference square = builder.createAnnotationSquare(page, QRectF(50, 150, 100, 60), 1.0, Qt::yellow, Qt::black, "Square", "Subject", "Contents");
    const PDFObjectReference polygon = builder.createAnnotationPolygon(page, { QPointF(30, 30), QPointF(130, 30), QPointF(80, 110) }, 1.0, Qt::yellow, Qt::black, "Polygon", "Subject", "Contents");
    const PDFObjectReference locked = builder.createAnnotationSquare(page, QRectF(190, 60, 70, 40), 1.0, Qt::yellow, Qt::black, "Locked", "Subject", "Contents");
    AnnotationToolsTestHelper::setFlags(builder, locked, PDFAnnotation::Locked);
    ToolsFixture fixture(builder.build());
    PDFWidgetAnnotationManager& annotations = fixture.annotations;

    const QColor selection(200, 30, 90);
    const QColor handle(250, 240, 20);
    const QColor point(10, 180, 40);
    const QColor rubberBand(40, 40, 250);
    const QColor badge(255, 0, 255);
    const QColor badgeBorder(0, 200, 200);
    PDFViewColors colors = PDFViewColors::getDefaultColors();
    colors.annotationSelection = selection;
    colors.annotationHandle = handle;
    colors.annotationPoint = point;
    colors.rubberBand = rubberBand;
    colors.lockBadge = badge;
    colors.lockBadgeBorder = badgeBorder;
    const QColor infoBackground(120, 250, 250);
    const QColor infoBorder(90, 90, 90);
    colors.infoText = QColor(0, 0, 180);
    colors.infoBackground = infoBackground;
    colors.infoBorder = infoBorder;
    const QColor infoShadow(255, 0, 0);
    colors.infoShadow = infoShadow;
    fixture.proxy()->setViewColors(colors);

    const QRectF frame = fixture.pageToDevice().mapRect(QRectF(50, 150, 100, 60)).normalized();
    const QPoint center = frame.center().toPoint();
    const QPoint rotationNear(qRound(frame.center().x()), qRound(frame.top() - 15.0));
    // The design: the frame 4 px outside of the annotation (1015:17767), the rotation handle 22 above it
    const QRectF designFrame = frame.adjusted(-4.0, -4.0, 4.0, 4.0);
    const QPoint rotationDesign(qRound(frame.center().x()), qRound(designFrame.top() - 22.0));
    const QPoint rotationDesignFar(qRound(frame.center().x()), qRound(designFrame.top() - 33.0));

    // Rows of the stem of the rotation handle without a pixel (a dashed stem has gaps)
    auto stemGaps = [&](const QImage& image)
    {
        int gaps = 0;
        for (int distance = 8; distance <= 15; ++distance)
        {
            const int y = qRound(frame.top() - distance);
            int maximumAlpha = 0;
            for (int x = qRound(frame.center().x()) - 1; x <= qRound(frame.center().x()) + 1; ++x)
            {
                maximumAlpha = qMax(maximumAlpha, image.pixelColor(x, y).alpha());
            }
            gaps += maximumAlpha < 60 ? 1 : 0;
        }
        return gaps;
    };

    // The fill 6 %, the rotation handle 12 at the distance 22, a point filled by the
    // handle color with the outline of the point color
    annotations.setSelectedAnnotations({ square });
    QImage image = fixture.drawMarkers();
    QCOMPARE(stemGaps(image), 0);
    QVERIFY(qAbs(image.pixelColor(center).alpha() - 15) <= 4);
    QVERIFY(annotations.isInteractionAt(rotationDesign, Qt::NoModifier));
    QVERIFY(!annotations.isInteractionAt(rotationNear, Qt::NoModifier));
    QVERIFY(!annotations.isInteractionAt(rotationDesignFar, Qt::NoModifier));

    // The frame 4 px outside of the annotation, the edge of the annotation inside of the fill,
    // the handles on the frame
    const int middleY = qRound(frame.top() + frame.height() * 0.25);
    QColor frameLine(0, 0, 0, 0);
    for (int x = qRound(designFrame.left()) - 1; x <= qRound(designFrame.left()) + 1; ++x)
    {
        frameLine = image.pixelColor(x, middleY).alpha() > frameLine.alpha() ? image.pixelColor(x, middleY) : frameLine;
    }
    QVERIFY(frameLine.alpha() > 150);
    QCOMPARE(frameLine.rgb(), selection.rgb());
    QVERIFY(qAbs(image.pixelColor(qRound(frame.left()) + 1, middleY).alpha() - 15) <= 4);
    QCOMPARE(image.pixelColor(qRound(frame.center().x()), qRound(designFrame.bottom())).rgb(), handle.rgb());
    QVERIFY(qAbs(image.pixelColor(qRound(frame.center().x()), qRound(frame.bottom()) - 6).alpha() - 15) <= 4);

    annotations.setSelectedAnnotations({ polygon });
    image = fixture.drawMarkers();
    const QPoint vertex = fixture.device(QPointF(30, 30));
    QCOMPARE(image.pixelColor(vertex).rgb(), handle.rgb());
    QVERIFY(ToolsFixture::countColor(image, point) > 0);

    // A multiple selection: the members have thin outlines without a fill, the frame holds the fill once
    annotations.setSelectedAnnotations({ square, polygon });
    image = fixture.drawMarkers();
    QVERIFY(qAbs(image.pixelColor(center).alpha() - 15) <= 4);

    // A locked annotation: the dashed frame and the round badge in the color of the outline
    annotations.setSelectedAnnotations({ locked });
    image = fixture.drawMarkers();
    QVERIFY(ToolsFixture::countColor(image, badgeBorder) > 20);
    QVERIFY(ToolsFixture::countColor(image, badge) > 10);
    const QRectF lockedFrame = fixture.pageToDevice().mapRect(QRectF(190, 60, 70, 40)).normalized();
    QCOMPARE(image.pixelColor(QPoint(qRound(lockedFrame.right() - 7.0), qRound(lockedFrame.top()))).rgb(), handle.rgb());

    // The box of the numbers of a drag (1017:18217): the fill and the outline of the view colors,
    // the shadow 0 / 4 / 16; the handle on the frame 4 px outside moves the edge of the annotation
    annotations.setSelectedAnnotations({ square });
    const QPoint corner = designFrame.bottomRight().toPoint();
    fixture.moveTo(corner);
    fixture.mouse(QEvent::MouseButtonPress, corner, Qt::LeftButton, Qt::LeftButton);
    fixture.mouse(QEvent::MouseMove, corner + QPoint(30, 30), Qt::NoButton, Qt::LeftButton);
    image = fixture.drawMarkers();
    QVERIFY(ToolsFixture::countColor(image, infoBackground, 2) > 100);
    QVERIFY(ToolsFixture::countColor(image, infoBorder, 2) > 20);
    QRect infoBox;
    for (int y = 0; y < image.height(); ++y)
    {
        for (int x = 0; x < image.width(); ++x)
        {
            const QColor pixel = image.pixelColor(x, y);
            if (pixel.alpha() == 255 && pixel.rgb() == infoBackground.rgb())
            {
                infoBox = infoBox.united(QRect(x, y, 1, 1));
            }
        }
    }
    QVERIFY(infoBox.isValid());
    const QColor shadowBelow = image.pixelColor(infoBox.center().x(), infoBox.bottom() + 4);
    QVERIFY(shadowBelow.alpha() > 40);
    QVERIFY(shadowBelow.red() > 200 && shadowBelow.green() < 60 && shadowBelow.blue() < 60);
    QVERIFY(image.pixelColor(infoBox.center().x(), infoBox.bottom() + 30).alpha() < 8);
    QVERIFY(image.pixelColor(infoBox.center().x(), infoBox.top() - 3).alpha() < image.pixelColor(infoBox.center().x(), infoBox.bottom() + 4).alpha());
    if (!qEnvironmentVariable("PDF4QT_APP_SCREENSHOTS").isEmpty())
    {
        image.save(qEnvironmentVariable("PDF4QT_APP_SCREENSHOTS") + QStringLiteral("/design-selection-drag.png"));
    }
    fixture.mouse(QEvent::MouseButtonRelease, corner + QPoint(30, 30), Qt::LeftButton, Qt::NoButton);
    {
        PDFDocumentDataLoaderDecorator loader(fixture.document.data());
        const QRectF resized = fixture.pageToDevice().mapRect(loader.readRectangle(fixture.entry(square, "Rect"), QRectF())).normalized();
        QVERIFY(AnnotationToolsTestHelper::fuzzyCompare(resized, frame.adjusted(0.0, 0.0, 30.0, 30.0)));
    }
    fixture.annotationKey(Qt::Key_Escape);

    // The rubber band: the fill 8 %
    annotations.clearSelection();
    fixture.moveTo(fixture.device(QPointF(200, 280)), Qt::ControlModifier);
    fixture.mouse(QEvent::MouseButtonPress, fixture.device(QPointF(200, 280)), Qt::LeftButton, Qt::LeftButton, Qt::ControlModifier);
    fixture.mouse(QEvent::MouseMove, fixture.device(QPointF(290, 230)), Qt::NoButton, Qt::LeftButton, Qt::ControlModifier);
    image = fixture.drawMarkers();
    QVERIFY(qAbs(image.pixelColor(fixture.device(QPointF(245, 255))).alpha() - 20) <= 4);
    QVERIFY(ToolsFixture::countColor(image, rubberBand) > 0);
    QVERIFY(fixture.annotationKey(Qt::Key_Escape));
}

void AnnotationToolsTest::selectTextPassThrough()
{
    TwoSquares squares;
    ToolsFixture fixture(squares.document);
    PDFWidgetAnnotationManager& annotations = fixture.annotations;
    PDFSelectTextTool* textTool = fixture.tools.getSelectTextTool();
    QVERIFY(textTool);
    fixture.tools.setActiveTool(PDFToolManager::SelectTextTool);
    QVERIFY(textTool->isActive());
    QVERIFY(textTool->getTextSelection().isEmpty());

    const QPoint onFirst = fixture.device(QPointF(80, 70));
    const QPoint emptyPlace = fixture.device(QPointF(250, 30));

    // Off (a text markup tool of the application is active): the tool takes the press,
    // nothing is selected
    QVERIFY(textTool->isAnnotationsSelectable());
    textTool->setAnnotationsSelectable(false);
    fixture.click(onFirst);
    QVERIFY(!annotations.hasSelection());

    // On: the annotation manager gets the press over an annotation
    textTool->setAnnotationsSelectable(true);
    QVERIFY(annotations.isInteractionAt(onFirst, Qt::NoModifier));
    QVERIFY(!annotations.isInteractionAt(emptyPlace, Qt::NoModifier));
    QVERIFY(annotations.isInteractionAt(emptyPlace, Qt::ControlModifier));
    QVERIFY(annotations.isInteractionAt(emptyPlace, Qt::ShiftModifier));
    QCOMPARE(annotations.getSelectableAnnotationsAt(onFirst), std::vector<PDFObjectReference>({ squares.first }));
    QVERIFY(annotations.getSelectableAnnotationsAt(emptyPlace).empty());

    fixture.click(onFirst);
    QVERIFY(annotations.isAnnotationSelected(squares.first));
    QVERIFY(textTool->isActive());

    // A handle of the selection belongs to the manager
    const QRectF frame = fixture.pageToDevice().mapRect(QRectF(50, 50, 60, 40)).normalized();
    QVERIFY(annotations.isInteractionAt(frame.bottomRight().toPoint(), Qt::NoModifier));

    // The keys of the annotation manager work while the text tool is active
    fixture.key(Qt::Key_Right);
    QCOMPARE(fixture.modificationCount, 1);
    QVERIFY(textTool->isActive());

    // Escape clears the annotation selection, the text tool stays active
    fixture.key(Qt::Key_Escape);
    QVERIFY(!annotations.hasSelection());
    QVERIFY(textTool->isActive());

    // A press elsewhere starts a text selection and deselects the annotations
    annotations.setSelectedAnnotations({ squares.second });
    fixture.click(emptyPlace);
    QVERIFY(!annotations.hasSelection());
    QVERIFY(textTool->isActive());

    // Rubber band with Ctrl
    const QPoint bandStart = fixture.device(QPointF(140, 140));
    const QPoint bandEnd = fixture.device(QPointF(200, 200));
    fixture.moveTo(bandStart, Qt::ControlModifier);
    fixture.mouse(QEvent::MouseButtonPress, bandStart, Qt::LeftButton, Qt::LeftButton, Qt::ControlModifier);
    fixture.mouse(QEvent::MouseMove, bandEnd, Qt::NoButton, Qt::LeftButton, Qt::ControlModifier);
    fixture.mouse(QEvent::MouseButtonRelease, bandEnd, Qt::LeftButton, Qt::NoButton, Qt::ControlModifier);
    QVERIFY(annotations.isAnnotationSelected(squares.second));
    QVERIFY(!annotations.isAnnotationSelected(squares.first));

    // Delete through the widget
    fixture.key(Qt::Key_Delete);
    QCOMPARE(fixture.modificationCount, 2);
    const std::vector<PDFObjectReference> remaining = fixture.pageAnnotations();
    QVERIFY(std::find(remaining.cbegin(), remaining.cend(), squares.second) == remaining.cend());
    QVERIFY(textTool->isActive());

    // Off again: Escape turns the tool off
    textTool->setAnnotationsSelectable(false);
    fixture.key(Qt::Key_Escape);
    QVERIFY(!textTool->isActive());
}

void AnnotationToolsTest::persistentCreationTools()
{
    using Request = PDFAnnotationCreationRequest;

    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 300, 300));
    ToolsFixture fixture(builder.build());
    PDFDrawWidgetProxy* proxy = fixture.proxy();
    PDFToolManager* tools = &fixture.tools;
    QSignalSpy activeToolChanges(tools, &PDFToolManager::activeToolChanged);

    // The ellipse stays active, a second ellipse is created, Escape turns the tool off
    PDFCreateEllipseTool* ellipse = fixture.addTool(new PDFCreateEllipseTool(proxy, tools, tools));
    tools->setActiveTool(ellipse);
    activeToolChanges.clear();
    fixture.click(fixture.device(QPointF(20, 80)));
    fixture.click(fixture.device(QPointF(60, 110)));
    QCOMPARE(fixture.modificationCount, 1);
    QVERIFY(ellipse->isActive());
    fixture.click(fixture.device(QPointF(20, 140)));
    fixture.click(fixture.device(QPointF(60, 170)));
    QCOMPARE(fixture.modificationCount, 2);
    QVERIFY(ellipse->isActive());
    QCOMPARE(activeToolChanges.count(), 0);
    fixture.key(Qt::Key_Escape);
    QVERIFY(!ellipse->isActive());
    QCOMPARE(fixture.pageAnnotations().size(), size_t(2));

    // Line - the pick tool starts again (the second line has its own two points)
    PDFCreateLineTypeTool* line = fixture.addTool(new PDFCreateLineTypeTool(proxy, tools, PDFCreateLineTypeTool::Type::Line, tools));
    tools->setActiveTool(line);
    fixture.click(fixture.device(QPointF(100, 20)));
    fixture.click(fixture.device(QPointF(140, 20)));
    QCOMPARE(fixture.modificationCount, 3);
    QVERIFY(line->isActive());
    fixture.click(fixture.device(QPointF(100, 60)));
    QCOMPARE(fixture.modificationCount, 3);
    fixture.click(fixture.device(QPointF(140, 60)));
    QCOMPARE(fixture.modificationCount, 4);
    QVERIFY(line->isActive());

    // Rectangle
    PDFCreateLineTypeTool* rectangle = fixture.addTool(new PDFCreateLineTypeTool(proxy, tools, PDFCreateLineTypeTool::Type::Rectangle, tools));
    tools->setActiveTool(rectangle);
    fixture.click(fixture.device(QPointF(100, 100)));
    fixture.click(fixture.device(QPointF(130, 120)));
    QCOMPARE(fixture.modificationCount, 5);
    QVERIFY(rectangle->isActive());

    // Freehand curve - two strokes
    PDFCreateFreehandCurveTool* freehand = fixture.addTool(new PDFCreateFreehandCurveTool(proxy, tools, tools));
    tools->setActiveTool(freehand);
    for (const qreal y : { 200.0, 240.0 })
    {
        fixture.moveTo(fixture.device(QPointF(160, y)));
        fixture.mouse(QEvent::MouseButtonPress, fixture.device(QPointF(160, y)), Qt::LeftButton, Qt::LeftButton);
        fixture.mouse(QEvent::MouseMove, fixture.device(QPointF(180, y + 5)), Qt::NoButton, Qt::LeftButton);
        fixture.mouse(QEvent::MouseMove, fixture.device(QPointF(200, y + 10)), Qt::NoButton, Qt::LeftButton);
        fixture.mouse(QEvent::MouseButtonRelease, fixture.device(QPointF(220, y + 15)), Qt::LeftButton, Qt::NoButton);
    }
    QCOMPARE(fixture.modificationCount, 7);
    QVERIFY(freehand->isActive());

    // Stamp
    PDFCreateStampTool* stamp = fixture.addTool(new PDFCreateStampTool(proxy, tools, tools));
    stamp->setStamp(Stamp::Draft);
    tools->setActiveTool(stamp);
    fixture.click(fixture.device(QPointF(250, 30)));
    fixture.click(fixture.device(QPointF(250, 130)));
    QCOMPARE(fixture.modificationCount, 9);
    QVERIFY(stamp->isActive());
    tools->setActiveTool(nullptr);

    // The requests of the application: each place is one request, the tool stays active
    QSignalSpy requests(tools, &PDFToolManager::annotationCreationRequested);

    PDFCreateStickyNoteTool* sticky = fixture.addTool(new PDFCreateStickyNoteTool(proxy, tools, tools));
    tools->setActiveTool(sticky);
    fixture.click(fixture.device(QPointF(280, 200)));
    fixture.click(fixture.device(QPointF(280, 260)));
    QCOMPARE(requests.count(), 2);
    QVERIFY(sticky->isActive());
    QCOMPARE(requests.at(1).at(0).value<Request>().kind, Request::Kind::StickyNote);
    QCOMPARE(requests.at(1).at(0).value<Request>().pageReference, page);
    QVERIFY(AnnotationToolsTestHelper::fuzzyCompare(requests.at(1).at(0).value<Request>().point, QPointF(280, 260)));

    PDFCreateHyperlinkTool* hyperlink = fixture.addTool(new PDFCreateHyperlinkTool(proxy, tools, tools));
    tools->setActiveTool(hyperlink);
    fixture.click(fixture.device(QPointF(60, 180)));
    fixture.click(fixture.device(QPointF(90, 195)));
    fixture.click(fixture.device(QPointF(60, 200)));
    fixture.click(fixture.device(QPointF(90, 215)));
    QCOMPARE(requests.count(), 4);
    QVERIFY(hyperlink->isActive());
    QVERIFY(AnnotationToolsTestHelper::fuzzyCompare(requests.at(3).at(0).value<Request>().rectangle, QRectF(QPointF(60, 200), QPointF(90, 215))));

    // A receiver deleting the tool from its request - the tool is not touched any more
    QObject::connect(tools, &PDFToolManager::annotationCreationRequested, hyperlink, &QObject::deleteLater);
    QPointer<PDFCreateHyperlinkTool> hyperlinkGuard(hyperlink);
    fixture.click(fixture.device(QPointF(60, 230)));
    fixture.click(fixture.device(QPointF(90, 245)));
    QCOMPARE(requests.count(), 5);
    QTRY_VERIFY(hyperlinkGuard.isNull());
    QVERIFY(!tools->getActiveTool());

    // A receiver deleting the tool later from the modification of the document
    QObject::connect(tools, &PDFToolManager::documentModified, stamp, &QObject::deleteLater);
    QPointer<PDFCreateStampTool> stampGuard(stamp);
    tools->setActiveTool(stamp);
    fixture.click(fixture.device(QPointF(250, 200)));
    QCOMPARE(fixture.modificationCount, 10);
    QTRY_VERIFY(stampGuard.isNull());
    QVERIFY(!tools->getActiveTool());
    fixture.target()->grab();
}

void AnnotationToolsTest::toolDestroyedWhileActive()
{
    TwoSquares squares;
    ToolsFixture fixture(squares.document);
    PDFToolManager* tools = &fixture.tools;
    QSignalSpy activeToolChanges(tools, &PDFToolManager::activeToolChanged);

    PDFCreateEllipseTool* ellipse = fixture.addTool(new PDFCreateEllipseTool(fixture.proxy(), tools, tools));
    tools->setActiveTool(ellipse);
    QCOMPARE(activeToolChanges.count(), 1);
    fixture.click(fixture.device(QPointF(220, 20)));

    // The application deletes the active tool - the listeners learn, that no tool is
    // active, the proxy does not draw it any more (valgrind), the input goes on
    delete ellipse;
    QVERIFY(!tools->getActiveTool());
    QCOMPARE(activeToolChanges.count(), 2);
    QVERIFY(!activeToolChanges.last().at(0).value<PDFWidgetTool*>());
    fixture.target()->grab();
    fixture.key(Qt::Key_Escape);
    fixture.click(fixture.device(QPointF(80, 70)));
    QVERIFY(fixture.annotations.isAnnotationSelected(squares.first));

    // An inactive tool deleted - no notification
    PDFCreateStampTool* stamp = fixture.addTool(new PDFCreateStampTool(fixture.proxy(), tools, tools));
    delete stamp;
    QCOMPARE(activeToolChanges.count(), 2);
    tools->setActiveTool(PDFToolManager::SelectTextTool);
    QCOMPARE(activeToolChanges.count(), 3);
}

void AnnotationToolsTest::reviewReadOnlyMultiSelection()
{
    // Several selected annotations of a read only manager have no handles (the layout of
    // the handles takes only the transformable annotations - none of a read only manager)
    TwoSquares squares;
    ToolsFixture fixture(squares.document);
    PDFWidgetAnnotationManager& annotations = fixture.annotations;
    annotations.setSelectedAnnotations({ squares.first, squares.second });
    const int editablePixels = ToolsFixture::countDrawn(fixture.drawMarkers());

    annotations.setReadOnly(true);
    QCOMPARE(annotations.getSelectedAnnotations().size(), size_t(2));
    const int readOnlyPixels = ToolsFixture::countDrawn(fixture.drawMarkers());
    QVERIFY(readOnlyPixels > 0);
    QVERIFY(readOnlyPixels < editablePixels);

    // The handle at the corner of the frame outside of the annotations is no interaction
    const QPoint rotationArea = fixture.device(QPointF(50, 190));
    annotations.setReadOnly(false);
    const bool editableInteraction = annotations.isInteractionAt(rotationArea, Qt::NoModifier);
    annotations.setReadOnly(true);
    QVERIFY(!annotations.isInteractionAt(rotationArea, Qt::NoModifier));
    QVERIFY(editableInteraction);
}

void AnnotationToolsTest::reviewHiddenLeavesSelection()
{
    TwoSquares squares;
    ToolsFixture fixture(squares.document);
    PDFWidgetAnnotationManager& annotations = fixture.annotations;
    annotations.setSelectedAnnotations({ squares.first, squares.second });
    QSignalSpy selectionChanges(&annotations, &PDFWidgetAnnotationManager::selectionChanged);

    // A hidden annotation leaves the selection, the other one stays
    QVERIFY(annotations.setAnnotationsHidden({ squares.first }, true));
    QCOMPARE(annotations.getSelectedAnnotations(), std::vector<PDFObjectReference>({ squares.second }));
    QVERIFY(selectionChanges.count() > 0);

    // The keys do not move the hidden annotation
    annotations.setSelectedAnnotations({ squares.second });
    QVERIFY(annotations.setAnnotationsHidden({ squares.second }, true));
    QVERIFY(!annotations.hasSelection());
    fixture.annotationKey(Qt::Key_Right);
    QCOMPARE(fixture.modificationCount, 2);
}

void AnnotationToolsTest::reviewAnnotationsOutsideOfView()
{
    // An annotation without the entry P on a page, which is not displayed (a list of all
    // annotations - the Notes), is hidden and deleted too
    PDFDocumentBuilder builder;
    std::vector<PDFObjectReference> pages;
    for (int i = 0; i < 6; ++i)
    {
        pages.push_back(builder.appendPage(QRectF(0, 0, 300, 3000)));
    }
    const PDFObjectReference first = builder.createAnnotationSquare(pages.back(), QRectF(50, 50, 60, 40), 1.0, Qt::yellow, Qt::black, "First", "Subject", "Contents");
    const PDFObjectReference second = builder.createAnnotationSquare(pages.back(), QRectF(150, 50, 60, 40), 1.0, Qt::yellow, Qt::black, "Second", "Subject", "Contents");
    for (const PDFObjectReference& annotation : { first, second })
    {
        PDFObjectFactory factory;
        factory.beginDictionary();
        factory.beginDictionaryItem("P");
        factory << PDFObject();
        factory.endDictionaryItem();
        factory.endDictionary();
        builder.mergeTo(annotation, factory.takeObject());
    }
    ToolsFixture fixture(builder.build());
    const std::vector<PDFInteger> currentPages = fixture.widget.getDrawWidget()->getCurrentPages();
    QVERIFY(std::find(currentPages.cbegin(), currentPages.cend(), PDFInteger(5)) == currentPages.cend());

    QVERIFY(fixture.annotations.setAnnotationsHidden({ first }, true));
    QCOMPARE(fixture.modificationCount, 1);
    QVERIFY(fixture.flags(first).testFlag(PDFAnnotation::Hidden));

    QVERIFY(fixture.annotations.deleteAnnotations({ first, second }));
    QCOMPARE(fixture.modificationCount, 2);
    QVERIFY(fixture.document->getCatalog()->getPage(5)->getAnnotations().empty());
}

void AnnotationToolsTest::noteIconIsMemo()
{
    // The icon Note of a text annotation without an appearance stream is a memo (U+1F4DD),
    // not a musical note (owner decision O20); the other icons are unchanged
    const QString memo = QString::fromUtf16(u"\U0001F4DD");
    QCOMPARE(PDFTextAnnotation::getTextForIcon("Note"), memo);
    QVERIFY(PDFTextAnnotation::getTextForIcon("Note") != QString::fromUtf16(u"♪"));
    QCOMPARE(PDFTextAnnotation::getTextForIcon("Comment"), QString::fromUtf16(u"\U0001F4AC"));
    QCOMPARE(PDFTextAnnotation::getTextForIcon("Key"), QString::fromUtf16(u"\U0001F511"));
    QCOMPARE(PDFTextAnnotation::getTextForIcon("Paragraph"), QString::fromUtf16(u"¶"));
    QCOMPARE(PDFTextAnnotation::getTextForIcon("Unknown"), QString("?"));

    // A /Note annotation without an appearance stream is drawn: the circle and the symbol
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 200, 200));
    const PDFObjectReference note = builder.createAnnotationText(page, QRectF(50, 50, 0, 0), TextAnnotationIcon::Note, "Note", "Subject", "Contents", false);
    PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem("AP");
    factory << PDFObject();
    factory.endDictionaryItem();
    factory.endDictionary();
    builder.mergeTo(note, factory.takeObject());
    const PDFDocument document = builder.build();

    PDFAnnotationPtr annotation = PDFAnnotation::parse(&document.getStorage(), note);
    QVERIFY(annotation);
    QCOMPARE(annotation->getType(), AnnotationType::Text);
    QCOMPARE(static_cast<const PDFTextAnnotation*>(annotation.data())->getIconName(), QByteArray("Note"));

    QImage image(200, 200, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QFont font;
    {
        QPainter painter(&image);
        painter.setRenderHint(QPainter::Antialiasing);
        AnnotationDrawParameters parameters;
        parameters.painter = &painter;
        parameters.annotation = annotation.data();
        parameters.key.first = PDFAppeareanceStreams::Appearance::Normal;
        annotation->draw(parameters);
        font = painter.font();
        QVERIFY(parameters.boundingRectangle.isValid());
    }

    const QRectF rectangle = annotation->getRectangle();
    const QPointF center = QRectF(rectangle.topLeft(), QSizeF(32, 32)).center();
    QVERIFY(ToolsFixture::countColor(image, QColor(Qt::yellow), 40) > 100);

    // The symbol inside of the circle, when a font of the platform has the memo
    font.setPixelSize(16);
    if (QFontMetricsF(font).inFontUcs4(0x1F4DD))
    {
        int symbolPixels = 0;
        for (int y = 0; y < image.height(); ++y)
        {
            for (int x = 0; x < image.width(); ++x)
            {
                const QColor pixel = image.pixelColor(x, y);
                if (QLineF(center, QPointF(x + 0.5, y + 0.5)).length() < 10.0 && pixel.alpha() > 100 && pixel.red() < 80 && pixel.green() < 80)
                {
                    ++symbolPixels;
                }
            }
        }
        QVERIFY(symbolPixels > 0);
    }
    else
    {
        qInfo("No font of the platform has U+1F4DD - the symbol is not checked");
    }
}

void AnnotationToolsTest::reviewLinksSelected()
{
    // Page 300 x 300: a web link (50, 50, 60, 40), a square (150, 150, 40, 40)
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 300, 300));
    const PDFObjectReference link = builder.createAnnotationLink(page, QRectF(50, 50, 60, 40), QStringLiteral("https://example.com/"), LinkHighlightMode::Invert);
    const PDFObjectReference square = builder.createAnnotationSquare(page, QRectF(150, 150, 40, 40), 1.0, Qt::yellow, Qt::black, "Square", "Subject", "Contents");
    ToolsFixture fixture(builder.build());
    PDFWidgetAnnotationManager& annotations = fixture.annotations;
    PDFSelectTextTool* textTool = fixture.tools.getSelectTextTool();
    QVERIFY(textTool);
    textTool->setAnnotationsSelectable(true);
    fixture.tools.setActiveTool(PDFToolManager::SelectTextTool);

    QSignalSpy followed(&annotations, &PDFWidgetAnnotationManager::actionTriggered);
    QSignalSpy menus(&annotations, &PDFWidgetAnnotationManager::menuRequested);
    QSignalSpy properties(&annotations, &PDFWidgetAnnotationManager::propertiesRequested);
    const QPoint onLink = fixture.device(QPointF(80, 70));

    // The link is selectable, a plain click follows it and does not select it
    QCOMPARE(annotations.getSelectableAnnotationsAt(onLink), std::vector<PDFObjectReference>({ link }));

    // A plain press on the link is not an interaction of the selection
    fixture.moveTo(onLink);
    QVERIFY(!annotations.isInteractionAt(onLink, Qt::NoModifier));
    QVERIFY(annotations.isInteractionAt(onLink, Qt::ControlModifier));
    QVERIFY(annotations.isInteractionAt(onLink, Qt::AltModifier));
    fixture.click(onLink);
    QCOMPARE(followed.count(), 1);
    QVERIFY(!annotations.hasSelection());
    QVERIFY(textTool->isActive());

    // The link under the cursor is not outlined (it is a link to follow), with Ctrl it is
    annotations.clearSelection();
    fixture.moveTo(onLink);
    QCOMPARE(ToolsFixture::countDrawn(fixture.drawMarkers()), 0);
    fixture.moveTo(onLink, Qt::ControlModifier);
    QVERIFY(ToolsFixture::countDrawn(fixture.drawMarkers()) > 0);

    // Ctrl + click selects the link (no follow); a plain click on the selected link
    // follows it too and keeps it selected (owner 2026-10-25: a plain click always
    // follows a link, Ctrl + click edits it)
    fixture.click(onLink, Qt::ControlModifier);
    QCOMPARE(annotations.getSelectedAnnotations(), std::vector<PDFObjectReference>({ link }));
    QCOMPARE(followed.count(), 1);
    fixture.click(onLink);
    QVERIFY(annotations.isAnnotationSelected(link));
    QCOMPARE(followed.count(), 2);
    QCOMPARE(fixture.modificationCount, 0);

    // A press, which has moved past the drag distance, is no click - nothing is followed
    // (a link, which is not selected, is not moved by it either)
    annotations.clearSelection();
    const QPoint movedOnLink = onLink + QPoint(QApplication::startDragDistance() + 2, 0);
    QCOMPARE(annotations.getSelectableAnnotationsAt(movedOnLink), std::vector<PDFObjectReference>({ link }));
    fixture.moveTo(onLink);
    fixture.mouse(QEvent::MouseButtonPress, onLink, Qt::LeftButton, Qt::LeftButton);
    fixture.mouse(QEvent::MouseMove, movedOnLink, Qt::NoButton, Qt::LeftButton);
    fixture.mouse(QEvent::MouseButtonRelease, movedOnLink, Qt::LeftButton, Qt::NoButton);
    QCOMPARE(followed.count(), 2);
    QVERIFY(!annotations.hasSelection());
    QCOMPARE(fixture.modificationCount, 0);
    fixture.click(onLink, Qt::ControlModifier);
    QVERIFY(annotations.isAnnotationSelected(link));

    // Its properties by the keyboard (the link properties of the application)
    QVERIFY(fixture.annotationKey(Qt::Key_Return));
    QCOMPARE(properties.count(), 1);
    QCOMPARE(properties.last().at(0).value<PDFObjectReference>(), link);

    // A right click on a link, which is not selected, selects it and asks for its menu
    annotations.clearSelection();
    fixture.rightClick(onLink);
    QVERIFY(annotations.isAnnotationSelected(link));
    QVERIFY(!menus.isEmpty());
    const PDFAnnotationMenuRequest request = menus.last().at(0).value<PDFAnnotationMenuRequest>();
    QCOMPARE(request.kind, PDFAnnotationMenuRequest::Kind::Selection);
    QCOMPARE(request.annotation, link);
    QCOMPARE(followed.count(), 2);

    // Alt + click and the rubber band take links too; the link is deleted as one change
    annotations.clearSelection();
    fixture.click(onLink, Qt::AltModifier);
    QVERIFY(annotations.isAnnotationSelected(link));
    QCOMPARE(followed.count(), 2);
    QVERIFY(annotations.deleteAnnotations({ link }));
    QCOMPARE(fixture.modificationCount, 1);
    const std::vector<PDFObjectReference> remaining = fixture.pageAnnotations();
    QVERIFY(std::find(remaining.cbegin(), remaining.cend(), link) == remaining.cend());
    QVERIFY(std::find(remaining.cbegin(), remaining.cend(), square) != remaining.cend());
}

void AnnotationToolsTest::reviewLinkDragPans()
{
    // Hand (owner 2026-10-25): without a tool, a drag, which starts on a link, which is
    // not selected, pans the page as a drag elsewhere - past the drag distance, from the
    // press on, with the closed hand - and follows nothing; a click (also with a jitter
    // below the distance) follows the link; a drag of a selected link is its drag, not
    // a pan; Select text does not pan
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 300, 300));
    builder.appendPage(QRectF(0, 0, 300, 300));
    builder.appendPage(QRectF(0, 0, 300, 300));
    const PDFObjectReference link = builder.createAnnotationLink(page, QRectF(50, 50, 60, 40), QStringLiteral("https://example.com/"), LinkHighlightMode::Invert);
    ToolsFixture fixture(builder.build());
    PDFWidgetAnnotationManager& annotations = fixture.annotations;
    QVERIFY(!fixture.tools.getActiveTool());
    QSignalSpy followed(&annotations, &PDFWidgetAnnotationManager::actionTriggered);
    QWidget* canvas = fixture.target();
    QPointF linkPoint(80, 70);
    const int distance = QApplication::startDragDistance();
    const QPoint offset(0, -(distance + 30));

    auto drag = [&fixture](QPoint from, QPoint to)
    {
        fixture.moveTo(from);
        fixture.mouse(QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton);
        fixture.mouse(QEvent::MouseMove, to, Qt::NoButton, Qt::LeftButton);
        fixture.mouse(QEvent::MouseButtonRelease, to, Qt::LeftButton, Qt::NoButton);
    };

    // Within the drag distance nothing moves, past it the page follows the pointer from
    // the press on with the closed hand; the release follows nothing
    QPoint onLink = fixture.device(linkPoint);
    fixture.moveTo(onLink);
    fixture.mouse(QEvent::MouseButtonPress, onLink, Qt::LeftButton, Qt::LeftButton);
    fixture.mouse(QEvent::MouseMove, onLink + QPoint(0, -1), Qt::NoButton, Qt::LeftButton);
    QCOMPARE(fixture.device(linkPoint), onLink);
    QVERIFY(canvas->cursor().shape() != Qt::ClosedHandCursor);
    fixture.mouse(QEvent::MouseMove, onLink + offset, Qt::NoButton, Qt::LeftButton);
    QCOMPARE(fixture.device(linkPoint), onLink + offset);
    QCOMPARE(canvas->cursor().shape(), Qt::ClosedHandCursor);
    fixture.mouse(QEvent::MouseMove, onLink + offset + QPoint(0, -10), Qt::NoButton, Qt::LeftButton);
    QCOMPARE(fixture.device(linkPoint), onLink + offset + QPoint(0, -10));
    fixture.mouse(QEvent::MouseButtonRelease, onLink + offset + QPoint(0, -10), Qt::LeftButton, Qt::NoButton);
    QVERIFY(canvas->cursor().shape() != Qt::ClosedHandCursor);
    QCOMPARE(followed.count(), 0);
    QVERIFY(!annotations.hasSelection());
    QCOMPARE(fixture.modificationCount, 0);

    // A click follows the link, also with a jitter below the drag distance
    onLink = fixture.device(linkPoint);
    fixture.click(onLink);
    QCOMPARE(followed.count(), 1);
    drag(onLink, onLink + QPoint(1, 0));
    QCOMPARE(followed.count(), 2);
    QCOMPARE(fixture.device(linkPoint), onLink);

    // A selected link is dragged as an annotation (over its page it is moved by the view),
    // not panned, not followed
    fixture.click(onLink, Qt::ControlModifier);
    QVERIFY(annotations.isAnnotationSelected(link));
    drag(onLink, onLink + offset);
    QCOMPARE(fixture.device(linkPoint), onLink);
    QCOMPARE(followed.count(), 2);
    QCOMPARE(fixture.modificationCount, 1);
    annotations.clearSelection();
    onLink += offset;
    linkPoint = fixture.pageToDevice().inverted().map(QPointF(onLink));

    // A lost release: a move without the button pans nothing
    fixture.moveTo(onLink);
    fixture.mouse(QEvent::MouseButtonPress, onLink, Qt::LeftButton, Qt::LeftButton);
    fixture.mouse(QEvent::MouseMove, onLink + offset, Qt::NoButton, Qt::NoButton);
    QCOMPARE(fixture.device(linkPoint), onLink);
    fixture.mouse(QEvent::MouseButtonRelease, onLink + offset, Qt::LeftButton, Qt::NoButton);

    // Select text (the links are clickable): a drag from a link neither pans nor selects
    PDFSelectTextTool* textTool = fixture.tools.getSelectTextTool();
    QVERIFY(textTool);
    textTool->setAnnotationsSelectable(true);
    fixture.tools.setActiveTool(PDFToolManager::SelectTextTool);
    drag(onLink, onLink + offset);
    QCOMPARE(fixture.device(linkPoint), onLink);
    QCOMPARE(followed.count(), 2);
    QVERIFY(!annotations.hasSelection());
    fixture.click(onLink);
    QCOMPARE(followed.count(), 3);
}

void AnnotationToolsTest::reviewLinksMovable()
{
    // Owner (O20): a selected link is moved and resized by the mouse (its Rect and its
    // QuadPoints); a Locked link is not (ISO 32000-2, Table 167) - no handles, the lock badge
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 300, 300));
    const PDFObjectReference link = builder.createAnnotationLink(page, QRectF(50, 50, 60, 40), QStringLiteral("https://example.com/"), LinkHighlightMode::Invert);
    {
        PDFObjectFactory factory;
        factory.beginDictionary();
        factory.beginDictionaryItem("QuadPoints");
        factory << std::vector<PDFReal>{ 55, 55, 105, 55, 105, 85, 55, 85 };
        factory.endDictionaryItem();
        factory.endDictionary();
        builder.mergeTo(link, factory.takeObject());
    }
    const PDFObjectReference locked = builder.createAnnotationLink(page, QRectF(150, 150, 60, 40), QStringLiteral("https://example.com/"), LinkHighlightMode::Invert);
    AnnotationToolsTestHelper::setFlags(builder, locked, PDFAnnotation::Locked);
    ToolsFixture fixture(builder.build());
    PDFWidgetAnnotationManager& annotations = fixture.annotations;
    PDFSelectTextTool* textTool = fixture.tools.getSelectTextTool();
    QVERIFY(textTool);
    textTool->setAnnotationsSelectable(true);
    fixture.tools.setActiveTool(PDFToolManager::SelectTextTool);
    PDFViewColors colors = PDFViewColors::getDefaultColors();
    colors.annotationHandle = QColor(250, 240, 20);
    colors.lockBadge = QColor(255, 0, 255);
    fixture.proxy()->setViewColors(colors);
    QSignalSpy followed(&annotations, &PDFWidgetAnnotationManager::actionTriggered);

    auto readRectangle = [&fixture](PDFObjectReference annotation)
    {
        PDFDocumentDataLoaderDecorator loader(fixture.document.data());
        return loader.readRectangle(fixture.entry(annotation, "Rect"), QRectF()).normalized();
    };
    auto readQuadPoints = [&fixture](PDFObjectReference annotation)
    {
        PDFDocumentDataLoaderDecorator loader(fixture.document.data());
        return loader.readNumberArray(fixture.entry(annotation, "QuadPoints"));
    };
    auto drag = [&fixture](QPoint from, QPoint to)
    {
        fixture.moveTo(from);
        fixture.mouse(QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton);
        fixture.mouse(QEvent::MouseMove, (from + to) / 2, Qt::NoButton, Qt::LeftButton);
        fixture.mouse(QEvent::MouseMove, to, Qt::NoButton, Qt::LeftButton);
        fixture.mouse(QEvent::MouseButtonRelease, to, Qt::LeftButton, Qt::NoButton);
    };

    // A drag on a link, which is not selected, changes nothing
    const QPoint onLink = fixture.device(QPointF(80, 70));
    drag(onLink, onLink + QPoint(40, 0));
    QCOMPARE(fixture.modificationCount, 0);

    // Selected (Ctrl + click), it has the handles of a box and it is moved by a drag
    // (the drag and drop of the annotations) - not followed - with its areas
    fixture.click(onLink, Qt::ControlModifier);
    QVERIFY(annotations.isAnnotationSelected(link));
    auto hasHandles = [&fixture, &colors](const QRectF& rectangle)
    {
        // The handles at the corners and at the middles of the edges of the frame 4 px outside
        const QImage image = fixture.drawMarkers();
        const QRectF frame = fixture.pageToDevice().mapRect(rectangle).normalized().adjusted(-4.0, -4.0, 4.0, 4.0);
        const std::array<QPointF, 4> places = { frame.bottomLeft(), frame.bottomRight(), QPointF(frame.center().x(), frame.bottom()), QPointF(frame.left(), frame.center().y()) };
        const auto isHandle = [&image, &colors](const QPointF& place) { return image.pixelColor(place.toPoint()).rgb() == colors.annotationHandle.rgb(); };
        const int count = int(std::count_if(places.cbegin(), places.cend(), isHandle));
        return count == 0 ? std::optional<bool>(false) : (count == int(places.size()) ? std::optional<bool>(true) : std::nullopt);
    };
    QCOMPARE(hasHandles(readRectangle(link)), std::optional<bool>(true));
    fixture.mouse(QEvent::MouseButtonPress, onLink, Qt::LeftButton, Qt::LeftButton);
    std::unique_ptr<QMimeData> dragData(annotations.createAnnotationDragData());
    QVERIFY(dragData);
    QVERIFY(annotations.handleAnnotationDrop(dragData.get(), onLink + QPoint(40, -20), Qt::MoveAction, false));
    fixture.mouse(QEvent::MouseButtonRelease, onLink + QPoint(40, -20), Qt::LeftButton, Qt::NoButton);
    QCOMPARE(fixture.modificationCount, 1);
    QCOMPARE(followed.count(), 0);
    QRectF moved = readRectangle(link);
    QVERIFY(qAbs(moved.width() - 60.0) < 0.01 && qAbs(moved.height() - 40.0) < 0.01);
    QVERIFY(moved.left() > 55.0 && moved.top() > 52.0);
    std::vector<PDFReal> quadPoints = readQuadPoints(link);
    QCOMPARE(quadPoints.size(), size_t(8));
    QVERIFY(qAbs(quadPoints[0] - (moved.left() + 5.0)) < 0.01);
    QVERIFY(qAbs(quadPoints[1] - (moved.top() + 5.0)) < 0.01);
    QVERIFY(annotations.isAnnotationSelected(link));

    // Resized by the bottom right handle: the areas are scaled with the rectangle and stay inside of it
    const QRectF frame = fixture.pageToDevice().mapRect(moved).normalized();
    const QPoint corner = frame.bottomRight().toPoint();
    QVERIFY(annotations.isInteractionAt(corner, Qt::NoModifier));
    drag(corner, corner + QPoint(30, 20));
    QCOMPARE(fixture.modificationCount, 2);
    const QRectF resized = readRectangle(link);
    QVERIFY2(resized.width() > 65.0 && resized.height() > 42.0, qPrintable(QString("%1 x %2").arg(resized.width()).arg(resized.height())));
    quadPoints = readQuadPoints(link);
    QCOMPARE(quadPoints.size(), size_t(8));
    for (size_t i = 0; i < quadPoints.size(); i += 2)
    {
        QVERIFY(resized.adjusted(-0.01, -0.01, 0.01, 0.01).contains(QPointF(quadPoints[i], quadPoints[i + 1])));
    }
    QVERIFY(quadPoints[2] - quadPoints[0] > 50.0 + 0.5);

    // Locked: selected with the lock badge and without handles, a drag does not move it
    annotations.clearSelection();
    const QPoint onLocked = fixture.device(QPointF(180, 170));
    fixture.click(onLocked, Qt::ControlModifier);
    QVERIFY(annotations.isAnnotationSelected(locked));
    const QImage lockedImage = fixture.drawMarkers();
    QVERIFY(ToolsFixture::countColor(lockedImage, colors.lockBadge) > 0);
    QCOMPARE(hasHandles(readRectangle(locked)), std::optional<bool>(false));
    const QRectF lockedRectangle = readRectangle(locked);
    fixture.mouse(QEvent::MouseButtonPress, onLocked, Qt::LeftButton, Qt::LeftButton);
    std::unique_ptr<QMimeData> lockedData(annotations.createAnnotationDragData());
    QVERIFY(!lockedData || !annotations.handleAnnotationDrop(lockedData.get(), onLocked + QPoint(40, 20), Qt::MoveAction, false));
    fixture.mouse(QEvent::MouseButtonRelease, onLocked, Qt::LeftButton, Qt::NoButton);
    QCOMPARE(followed.count(), 1); // a plain click always follows a link, also a selected one
    drag(onLocked, onLocked + QPoint(40, 20));
    const QPoint lockedCorner = fixture.pageToDevice().mapRect(lockedRectangle).normalized().bottomRight().toPoint();
    drag(lockedCorner, lockedCorner + QPoint(30, 20));
    QCOMPARE(fixture.modificationCount, 2);
    QCOMPARE(readRectangle(locked), lockedRectangle);
    QCOMPARE(followed.count(), 1); // a drag is no click

    // A plain click on the selected (movable) link follows it, the link stays in its place
    const QRectF linkRectangle = readRectangle(link);
    const QPoint onMovedLink = fixture.device(linkRectangle.center());
    annotations.clearSelection();
    fixture.click(onMovedLink, Qt::ControlModifier);
    QVERIFY(annotations.isAnnotationSelected(link));
    QCOMPARE(followed.count(), 1);
    fixture.click(onMovedLink);
    QCOMPARE(followed.count(), 2);
    QCOMPARE(readRectangle(link), linkRectangle);
    QCOMPARE(fixture.modificationCount, 2);
}

/// A view, which owns the widget and its managers on the heap (as the document view of the
/// application): a receiver of their signals closes it by the rule of the application
class RetirableToolsView : public QWidget
{
public:
    explicit RetirableToolsView(PDFDocument initialDocument) :
        QWidget(nullptr),
        document(new PDFDocument(std::move(initialDocument)))
    {
        widget = new PDFWidget(&cms, RendererEngine::QPainter, this);
        widget->resize(800, 800);
        widget->getDrawWidget()->getWidget()->resize(800, 800);
        annotations = new PDFWidgetAnnotationManager(widget->getDrawWidgetProxy(), this);
        tools = new PDFToolManager(widget->getDrawWidgetProxy(), this);
        widget->setAnnotationManager(annotations);
        widget->setToolManager(tools);
        const PDFModifiedDocument modified(document, nullptr);
        widget->setDocument(modified, {});
        annotations->setDocument(modified);
        tools->setDocument(modified);
    }

    virtual ~RetirableToolsView() override
    {
        // As the view of the application: nothing is emitted any more, the managers are
        // detached from the widget and the document, then they go
        tools->disconnect();
        annotations->disconnect();
        tools->blockSignals(true);
        annotations->blockSignals(true);
        tools->setActiveTool(nullptr);
        tools->setDocument(PDFModifiedDocument());
        annotations->setDocument(PDFModifiedDocument());
        widget->setDocument(PDFModifiedDocument(), {});
        widget->setAnnotationManager(nullptr);
        widget->setToolManager(nullptr);
        delete tools;
        delete annotations;
        delete widget;
    }

    /// The end of a view (of a tool) by the rule of the application
    static void close(QObject* object)
    {
        PDFDeferredDeletion::retire(object);
    }

    QWidget* target() const { return widget->getDrawWidget()->getWidget(); }

    /// No timer of the view runs (a retired view starts nothing)
    bool hasActiveTimer() const
    {
        const QList<QTimer*> timers = findChildren<QTimer*>();
        return std::any_of(timers.cbegin(), timers.cend(), [](const QTimer* timer) { return timer->isActive(); });
    }

    QPoint device(const QPointF& pagePoint) const
    {
        const PDFWidgetSnapshot snapshot = widget->getDrawWidgetProxy()->getSnapshot();
        return snapshot.items.empty() ? QPoint() : snapshot.items.front().pageToDeviceMatrix.map(pagePoint).toPoint();
    }

    static void mouse(const QPointer<RetirableToolsView>& view, QEvent::Type type, QPoint position, Qt::MouseButton button, Qt::MouseButtons buttons)
    {
        if (view && !PDFDeferredDeletion::isRetired(view))
        {
            QMouseEvent event(type, position, view->target()->mapToGlobal(position), button, buttons, Qt::NoModifier);
            QCoreApplication::sendEvent(view->target(), &event);
        }
    }

    static void click(const QPointer<RetirableToolsView>& view, QPoint position)
    {
        mouse(view, QEvent::MouseMove, position, Qt::NoButton, Qt::NoButton);
        mouse(view, QEvent::MouseButtonPress, position, Qt::LeftButton, Qt::LeftButton);
        mouse(view, QEvent::MouseButtonRelease, position, Qt::LeftButton, Qt::NoButton);
    }

    /// Adds a tool of the application, gives it the document and activates it
    template<typename Tool>
    Tool* start(Tool* tool)
    {
        tools->addTool(tool);
        tool->setDocument(PDFModifiedDocument(document, nullptr));
        tools->setActiveTool(tool);
        return tool;
    }

    PDFDocumentPointer document;
    PDFCMSManager cms{ nullptr };
    PDFWidget* widget = nullptr;
    PDFWidgetAnnotationManager* annotations = nullptr;
    PDFToolManager* tools = nullptr;
};

void AnnotationToolsTest::ownerRetiredFromEmissions_data()
{
    QTest::addColumn<QString>("site");

    for (const char* site : { "rectanglePicked", "documentModified", "activeToolChanged", "paste", "deletedAnnotation", "textSelectionRepaint",
                              "textSelectionChanged", "activationMessage", "copiedImage", "noteRequested", "ellipse", "freehand", "stamp" })
    {
        QTest::newRow(site) << QString::fromLatin1(site);
    }
}

void AnnotationToolsTest::ownerRetiredFromEmissions()
{
    // The application commits a change from the signals of the engine and that can close the tab
    // (with the view, the widget and the managers): the tab is retired - inert at once, deleted from
    // the event loop -, so the engine finishes its call on whole objects. It starts nothing in the
    // retired view and nothing reaches the receivers any more. A deletion instead of the retire is
    // a use of freed memory in every row (ASan)
    QFETCH(QString, site);

    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 300, 300));
    {
        PDFPageContentStreamBuilder contentBuilder(&builder);
        QPainter* painter = contentBuilder.begin(page);
        QVERIFY(painter);
        QImage image(20, 20, QImage::Format_RGB888);
        image.fill(Qt::darkGreen);
        // The coordinates of Qt, the y axis points down: the picture is at y 200 - 260 of the page
        painter->drawImage(QRectF(200, 40, 60, 60), image);
        contentBuilder.end(painter);
    }
    const PDFObjectReference square = builder.createAnnotationSquare(page, QRectF(50, 50, 60, 40), 1.0, Qt::yellow, Qt::black, "Square", "Subject", "Contents");

    // The rows of the text selection have a page with a text: (First) at 20 150, (Second) at 20 130
    const bool isText = site.startsWith(QStringLiteral("textSelection"));
    QPointer<RetirableToolsView> view = new RetirableToolsView(isText ? pdftest::ContentTestDocuments::createTaggedDocument() : builder.build());
    PDFDrawWidgetProxy* proxy = view->widget->getDrawWidgetProxy();
    PDFToolManager* tools = view->tools;

    PDFDeferredDeletion::setTestMode(true);
    const auto testModeGuard = qScopeGuard([]() { PDFDeferredDeletion::setTestMode(false); });
    QTest::failOnWarning(QRegularExpression(QString::fromLatin1(PDFDeferredDeletion::DROPPED_EVENT_MESSAGE)));

    // The receiver, which closes the view at the first call
    int calls = 0;
    auto close = [&view, &calls]()
    {
        if (++calls == 1)
        {
            RetirableToolsView::close(view.data());
        }
    };
    auto dragRectangle = [&view]()
    {
        RetirableToolsView::click(view, view->device(QPointF(150, 150)));
        if (view)
        {
            RetirableToolsView::click(view, view->device(QPointF(200, 200)));
        }
    };

    if (site == QStringLiteral("rectanglePicked"))
    {
        PDFPickTool* pickTool = view->start(new PDFPickTool(proxy, PDFPickTool::Mode::Rectangles, tools));
        QObject::connect(pickTool, &PDFPickTool::rectanglePicked, tools, close);
        dragRectangle();
    }
    else if (site == QStringLiteral("documentModified"))
    {
        view->start(new PDFCreateLineTypeTool(proxy, tools, PDFCreateLineTypeTool::Type::Rectangle, tools));
        QObject::connect(tools, &PDFToolManager::documentModified, tools, close);
        dragRectangle();
    }
    else if (site == QStringLiteral("activeToolChanged"))
    {
        // Escape ends the tool
        view->start(new PDFCreateLineTypeTool(proxy, tools, PDFCreateLineTypeTool::Type::Rectangle, tools));
        QObject::connect(tools, &PDFToolManager::activeToolChanged, tools, close);
        QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        QCoreApplication::sendEvent(view->target(), &escape);
    }
    else if (site == QStringLiteral("paste"))
    {
        view->annotations->setSelectedAnnotations({ square });
        view->annotations->copySelectedAnnotations();
        QVERIFY(view->annotations->canPasteAnnotations());
        QObject::connect(view->annotations, &PDFWidgetAnnotationManager::documentModified, view->annotations, close);
        view->annotations->pasteAnnotations(view->device(QPointF(200, 200)));
    }
    else if (site == QStringLiteral("deletedAnnotation"))
    {
        view->start(new PDFDeleteAnnotationTool(proxy, tools, tools));
        QObject::connect(tools, &PDFToolManager::documentModified, tools, close);
        RetirableToolsView::click(view, view->device(QPointF(80, 70)));
    }
    else if (site == QStringLiteral("textSelectionRepaint") || site == QStringLiteral("textSelectionChanged"))
    {
        // The selection is dragged over the text; the first change of the selection closes the view
        tools->setActiveTool(PDFToolManager::SelectTextTool);
        PDFSelectTextTool* selectTextTool = tools->getSelectTextTool();
        const QPoint first = view->device(QPointF(10, 170));
        const QPoint last = view->device(QPointF(150, 120));
        RetirableToolsView::mouse(view, QEvent::MouseMove, first, Qt::NoButton, Qt::NoButton);
        RetirableToolsView::mouse(view, QEvent::MouseButtonPress, first, Qt::LeftButton, Qt::LeftButton);
        bool isSelected = false;
        auto closeWithSelection = [&]()
        {
            isSelected = isSelected || selectTextTool->hasSelection();
            close();
        };
        if (site == QStringLiteral("textSelectionRepaint"))
        {
            QObject::connect(proxy, &PDFDrawWidgetProxy::repaintNeeded, tools, closeWithSelection);
        }
        else
        {
            QObject::connect(selectTextTool, &PDFSelectTextTool::selectionChanged, tools, closeWithSelection);
        }
        RetirableToolsView::mouse(view, QEvent::MouseButtonRelease, last, Qt::LeftButton, Qt::NoButton);
        QVERIFY(isSelected);
    }
    else if (site == QStringLiteral("activationMessage"))
    {
        PDFCreateLineTypeTool* line = new PDFCreateLineTypeTool(proxy, tools, PDFCreateLineTypeTool::Type::Line, tools);
        tools->addTool(line);
        QObject::connect(tools, &PDFToolManager::messageDisplayRequest, tools, close);
        line->setActive(true);
    }
    else if (site == QStringLiteral("copiedImage"))
    {
        // The change of the clipboard closes the view, before the tool says what it has copied
        view->resize(800, 800);
        view->show();
        tools->setActiveTool(PDFToolManager::ExtractImageTool);
        const QPoint position = view->device(QPointF(230, 230));
        QTRY_VERIFY_WITH_TIMEOUT((view->grab(), RetirableToolsView::mouse(view, QEvent::MouseMove, position + QPoint(1, 1), Qt::NoButton, Qt::NoButton),
                                  RetirableToolsView::mouse(view, QEvent::MouseMove, position, Qt::NoButton, Qt::NoButton),
                                  !proxy->getSnapshot().items.empty() && proxy->getSnapshot().items.front().compiledPage), 10000);
        RetirableToolsView::mouse(view, QEvent::MouseMove, position + QPoint(1, 1), Qt::NoButton, Qt::NoButton);
        QObject::connect(QApplication::clipboard(), &QClipboard::dataChanged, tools, close);
        RetirableToolsView::click(view, position);
    }
    else if (site == QStringLiteral("noteRequested"))
    {
        view->start(new PDFCreateStickyNoteTool(proxy, tools, tools));
        QObject::connect(tools, &PDFToolManager::annotationCreationRequested, tools, close);
        RetirableToolsView::click(view, view->device(QPointF(150, 150)));
    }
    else if (site == QStringLiteral("ellipse"))
    {
        view->start(new PDFCreateEllipseTool(proxy, tools, tools));
        QObject::connect(tools, &PDFToolManager::documentModified, tools, close);
        dragRectangle();
    }
    else if (site == QStringLiteral("freehand"))
    {
        view->start(new PDFCreateFreehandCurveTool(proxy, tools, tools));
        QObject::connect(tools, &PDFToolManager::documentModified, tools, close);
        const QPoint first = view->device(QPointF(100, 150));
        const QPoint last = view->device(QPointF(200, 200));
        RetirableToolsView::mouse(view, QEvent::MouseButtonPress, first, Qt::LeftButton, Qt::LeftButton);
        RetirableToolsView::mouse(view, QEvent::MouseMove, (first + last) / 2, Qt::NoButton, Qt::LeftButton);
        RetirableToolsView::mouse(view, QEvent::MouseButtonRelease, last, Qt::LeftButton, Qt::NoButton);
    }
    else if (site == QStringLiteral("stamp"))
    {
        view->start(new PDFCreateStampTool(proxy, tools, tools));
        QObject::connect(tools, &PDFToolManager::documentModified, tools, close);
        RetirableToolsView::click(view, view->device(QPointF(150, 150)));
    }
    else
    {
        QFAIL("Unknown site");
    }

    // One call: the retired view reports nothing more
    QCOMPARE(calls, 1);
    QVERIFY(view);
    QVERIFY(PDFDeferredDeletion::isRetired(view));
    QVERIFY(!view->hasActiveTimer());
    PDFDeferredDeletion::flush();
    QVERIFY(!view);
}

void AnnotationToolsTest::proxyOwnerRetiredFromEmissions_data()
{
    QTest::addColumn<QString>("operationName");

    for (const char* operation : { "update", "zoom", "zoomAtPoint", "zoomIn", "zoomOut", "zoomFit", "zoomFitWidth", "zoomFitHeight", "rotateRight", "rotateLeft",
                                   "documentStart", "documentEnd", "nextPage", "previousPage", "nextStep", "previousStep", "nextBlock", "goToPage", "goToPageFitWidth",
                                   "goToPageBlock", "goToPageAndEnsureVisible", "goToPageAndEnsureVisibleBlock", "scrollByPixels", "singlePage", "twoColumns",
                                   "customLayout", "destinationXYZ", "destinationXYZFitWidth", "destinationFit", "destinationFitH", "destinationFitV", "destinationFitR",
                                   "pageDecoration", "setDocument", "keyPageDown", "keyDown", "wheelSmooth", "wheel", "wheelNextBlock", "wheelSmoothNextBlock" })
    {
        QTest::newRow(operation) << QString::fromLatin1(operation);
    }
}

void AnnotationToolsTest::proxyOwnerRetiredFromEmissions()
{
    // Review RT6: the application closes its view (the document tab, the window) from the signals of
    // the proxy - drawSpaceChanged after the command Zoom In of the Tools panel. Every emission of every
    // operation of the proxy (and of the input of the draw widget) retires the owner once: the operation
    // ends on the whole objects, it starts no timer in the retired view and emits nothing more; the
    // view is deleted from the event loop
    QFETCH(QString, operationName);

    auto createDocument = []()
    {
        PDFDocumentBuilder builder;
        for (int i = 0; i < 6; ++i)
        {
            builder.appendPage(QRectF(0, 0, 300, 400));
        }
        return builder.build();
    };
    auto pageReference = [](RetirableToolsView* view, size_t index)
    {
        return view->document->getCatalog()->getPage(index)->getPageReference();
    };
    auto drawWidget = [](RetirableToolsView* view)
    {
        return view->widget->getDrawWidget()->getWidget();
    };
    auto sendKey = [drawWidget](RetirableToolsView* view, Qt::Key key)
    {
        QKeyEvent press(QEvent::KeyPress, key, Qt::NoModifier);
        QCoreApplication::sendEvent(drawWidget(view), &press);
    };
    auto sendWheel = [drawWidget](RetirableToolsView* view, int delta)
    {
        QWidget* target = drawWidget(view);
        const QPointF position(200, 200);
        QWheelEvent wheel(position, target->mapToGlobal(position), QPoint(), QPoint(0, delta), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(target, &wheel);
    };

    using Step = std::function<void(RetirableToolsView*)>;
    struct Operation
    {
        const char* name;
        Step setup;
        Step run;
    };

    auto performOperation = [](PDFDrawWidgetProxy::Operation operation) -> Step
    {
        return [operation](RetirableToolsView* view) { view->widget->getDrawWidgetProxy()->performOperation(operation); };
    };
    auto layout = [](PageLayout pageLayout) -> Step
    {
        return [pageLayout](RetirableToolsView* view) { view->widget->getDrawWidgetProxy()->setPageLayout(pageLayout); };
    };
    const Step none = [](RetirableToolsView*) { };
    const Step fitWidth = performOperation(PDFDrawWidgetProxy::ZoomFitWidth);
    const Step singlePageFit = [](RetirableToolsView* view)
    {
        view->widget->getDrawWidgetProxy()->setPageLayout(PageLayout::SinglePage);
        view->widget->getDrawWidgetProxy()->performOperation(PDFDrawWidgetProxy::ZoomFit);
    };
    const Step customLayout = layout(PageLayout::Custom);
    const Step noSmoothScrolling = [](RetirableToolsView* view) { view->widget->setSmoothWheelScrolling(false); };

    const std::vector<Operation> operations =
    {
        { "update", none, [](RetirableToolsView* view) { view->widget->getDrawWidgetProxy()->update(); } },
        { "zoom", none, [](RetirableToolsView* view) { PDFDrawWidgetProxy* proxy = view->widget->getDrawWidgetProxy(); proxy->zoom(proxy->getZoom() * 1.7); } },
        { "zoomAtPoint", none, [](RetirableToolsView* view) { PDFDrawWidgetProxy* proxy = view->widget->getDrawWidgetProxy(); proxy->zoom(proxy->getZoom() * 1.7, QPointF(120, 150)); } },
        { "zoomIn", none, performOperation(PDFDrawWidgetProxy::ZoomIn) },
        { "zoomOut", none, performOperation(PDFDrawWidgetProxy::ZoomOut) },
        { "zoomFit", none, performOperation(PDFDrawWidgetProxy::ZoomFit) },
        { "zoomFitWidth", none, performOperation(PDFDrawWidgetProxy::ZoomFitWidth) },
        { "zoomFitHeight", none, performOperation(PDFDrawWidgetProxy::ZoomFitHeight) },
        { "rotateRight", none, performOperation(PDFDrawWidgetProxy::RotateRight) },
        { "rotateLeft", none, performOperation(PDFDrawWidgetProxy::RotateLeft) },
        { "documentStart", none, performOperation(PDFDrawWidgetProxy::NavigateDocumentStart) },
        { "documentEnd", none, performOperation(PDFDrawWidgetProxy::NavigateDocumentEnd) },
        { "nextPage", none, performOperation(PDFDrawWidgetProxy::NavigateNextPage) },
        { "previousPage", none, performOperation(PDFDrawWidgetProxy::NavigatePreviousPage) },
        { "nextStep", none, performOperation(PDFDrawWidgetProxy::NavigateNextStep) },
        { "previousStep", none, performOperation(PDFDrawWidgetProxy::NavigatePreviousStep) },
        { "nextBlock", singlePageFit, performOperation(PDFDrawWidgetProxy::NavigateNextPage) },
        { "goToPage", none, [](RetirableToolsView* view) { view->widget->getDrawWidgetProxy()->goToPage(4); } },
        { "goToPageFitWidth", fitWidth, [](RetirableToolsView* view) { view->widget->getDrawWidgetProxy()->goToPage(4); } },
        { "goToPageBlock", singlePageFit, [](RetirableToolsView* view) { view->widget->getDrawWidgetProxy()->goToPage(4); } },
        { "goToPageAndEnsureVisible", none, [](RetirableToolsView* view) { view->widget->getDrawWidgetProxy()->goToPageAndEnsureVisible(5, QRectF(200, 20, 50, 50)); } },
        { "goToPageAndEnsureVisibleBlock", singlePageFit, [](RetirableToolsView* view) { view->widget->getDrawWidgetProxy()->goToPageAndEnsureVisible(5, QRectF(200, 20, 50, 50)); } },
        { "scrollByPixels", none, [](RetirableToolsView* view) { view->widget->getDrawWidgetProxy()->scrollByPixels(QPoint(-40, -300)); } },
        { "singlePage", none, layout(PageLayout::SinglePage) },
        { "twoColumns", none, layout(PageLayout::TwoColumnLeft) },
        { "customLayout", customLayout, [](RetirableToolsView* view)
            {
                PDFDrawSpaceController::LayoutItems items;
                for (PDFInteger i = 0; i < 6; ++i)
                {
                    items.emplace_back(0, i, 0, QRectF(0, i * 160.0, 110, 150));
                }
                view->widget->getDrawWidgetProxy()->setCustomPageLayout(std::move(items));
            } },
        { "destinationXYZ", none, [pageReference](RetirableToolsView* view) { view->widget->getDrawWidgetProxy()->goToDestination(PDFDestination::createXYZ(pageReference(view, 3), 20, 300, 2.0)); } },
        { "destinationXYZFitWidth", fitWidth, [pageReference](RetirableToolsView* view) { view->widget->getDrawWidgetProxy()->goToDestination(PDFDestination::createXYZ(pageReference(view, 3), 20, 300, 0.0)); } },
        { "destinationFit", none, [pageReference](RetirableToolsView* view) { view->widget->getDrawWidgetProxy()->goToDestination(PDFDestination::createFit(pageReference(view, 3))); } },
        { "destinationFitH", none, [pageReference](RetirableToolsView* view) { view->widget->getDrawWidgetProxy()->goToDestination(PDFDestination::createFitH(pageReference(view, 3), 200)); } },
        { "destinationFitV", none, [pageReference](RetirableToolsView* view) { view->widget->getDrawWidgetProxy()->goToDestination(PDFDestination::createFitV(pageReference(view, 3), 100)); } },
        { "destinationFitR", none, [pageReference](RetirableToolsView* view) { view->widget->getDrawWidgetProxy()->goToDestination(PDFDestination::createFitR(pageReference(view, 3), 50, 100, 150, 200)); } },
        { "pageDecoration", none, [](RetirableToolsView* view)
            {
                PDFPageDecoration decoration;
                decoration.margin = 24;
                view->widget->getDrawWidgetProxy()->setPageDecoration(decoration);
            } },
        { "setDocument", none, [createDocument](RetirableToolsView* view)
            {
                view->document.reset(new PDFDocument(createDocument()));
                view->widget->setDocument(PDFModifiedDocument(view->document, nullptr), {});
            } },
        { "keyPageDown", none, [sendKey](RetirableToolsView* view) { sendKey(view, Qt::Key_PageDown); } },
        { "keyDown", none, [sendKey](RetirableToolsView* view) { sendKey(view, Qt::Key_Down); } },
        { "wheelSmooth", none, [sendWheel](RetirableToolsView* view) { sendWheel(view, -120); } },
        { "wheel", noSmoothScrolling, [sendWheel](RetirableToolsView* view) { sendWheel(view, -120); } },
        { "wheelNextBlock", [singlePageFit, noSmoothScrolling](RetirableToolsView* view) { singlePageFit(view); noSmoothScrolling(view); }, [sendWheel](RetirableToolsView* view) { sendWheel(view, -120); } },
        { "wheelSmoothNextBlock", singlePageFit, [sendWheel](RetirableToolsView* view) { sendWheel(view, -120); } },
    };

    auto operationIt = std::find_if(operations.cbegin(), operations.cend(), [&operationName](const Operation& item) { return operationName == QLatin1String(item.name); });
    QVERIFY(operationIt != operations.cend());
    const Operation& operation = *operationIt;

    // The view of each run: shown (the scroll bars are visible), zoomed in and in the
    // middle of the document, so every operation changes the draw space
    auto createView = [&createDocument](const Step& setup)
    {
        QPointer<RetirableToolsView> view = new RetirableToolsView(createDocument());
        view->resize(800, 800);
        view->show();
        PDFDrawWidgetProxy* proxy = view->widget->getDrawWidgetProxy();
        proxy->zoom(1.5);
        proxy->goToPage(2);
        setup(view.data());
        return view;
    };

    // Retires the view at the given emission of the signal (never for -1) and counts the emissions
    auto connectClose = [](const QPointer<RetirableToolsView>& view, int signalIndex, int closeAt, int* counter)
    {
        PDFDrawWidgetProxy* proxy = view->widget->getDrawWidgetProxy();
        auto slot = [view, closeAt, counter]()
        {
            if (++(*counter) == closeAt && view)
            {
                RetirableToolsView::close(view.data());
            }
        };
        switch (signalIndex)
        {
            case 0:
                QObject::connect(proxy, &PDFDrawWidgetProxy::drawSpaceChanged, view.data(), slot);
                break;
            case 1:
                QObject::connect(proxy, &PDFDrawWidgetProxy::repaintNeeded, view.data(), slot);
                break;
            default:
                QObject::connect(proxy, &PDFDrawWidgetProxy::pageLayoutChanged, view.data(), slot);
                break;
        }
    };
    const std::array<const char*, 3> signalNames = { "drawSpaceChanged", "repaintNeeded", "pageLayoutChanged" };

    PDFDeferredDeletion::setTestMode(true);
    const auto testModeGuard = qScopeGuard([]() { PDFDeferredDeletion::setTestMode(false); });
    QTest::failOnWarning(QRegularExpression(QString::fromLatin1(PDFDeferredDeletion::DROPPED_EVENT_MESSAGE)));

    int sites = 0;
    for (int signalIndex = 0; signalIndex < int(signalNames.size()); ++signalIndex)
    {
        // The emissions of the operation (not of the destruction of the view)
        int emissions = 0;
        {
            int counter = 0;
            QPointer<RetirableToolsView> view = createView(operation.setup);
            connectClose(view, signalIndex, -1, &counter);
            operation.run(view.data());
            emissions = counter;
            QVERIFY(view);
            delete view.data();
        }

        for (int closeAt = 1; closeAt <= emissions; ++closeAt)
        {
            int counter = 0;
            QPointer<RetirableToolsView> view = createView(operation.setup);
            connectClose(view, signalIndex, closeAt, &counter);
            operation.run(view.data());

            const QByteArray site = QStringLiteral("%1 #%2").arg(QLatin1String(signalNames[signalIndex])).arg(closeAt).toLatin1();
            QVERIFY2(view, site.constData());
            QVERIFY2(PDFDeferredDeletion::isRetired(view), site.constData());
            QVERIFY2(counter == closeAt, site.constData());
            QVERIFY2(!view->hasActiveTimer(), site.constData());
            PDFDeferredDeletion::flush();
            QVERIFY2(!view, site.constData());
            ++sites;
        }
    }
    QVERIFY2(sites > 0, qPrintable(operationName));
}

/// A tool, which counts the draws and the moves of the mouse it gets
class CountingTool : public PDFWidgetTool
{
public:
    explicit CountingTool(PDFDrawWidgetProxy* proxy, QObject* parent) : PDFWidgetTool(proxy, parent) { }

    virtual void drawPostRendering(QPainter*, QRect) const override { ++drawCount; }
    virtual void mouseMoveEvent(QWidget*, QMouseEvent*) override { ++moveCount; }

    mutable int drawCount = 0;
    int moveCount = 0;
};

void AnnotationToolsTest::toolRetiredAlone_data()
{
    QTest::addColumn<bool>("isActive");
    QTest::newRow("active") << true;
    QTest::newRow("inactive") << false;
}

void AnnotationToolsTest::toolRetiredAlone()
{
    // The tools of a tool panel (Sign by Hand) belong to its part, not to the view: the part is retired
    // and the view stays. The tool manager, the canvas and the proxy forget the tools at once - not when
    // they are deleted -, the listeners learn that no tool is active
    QFETCH(bool, isActive);

    PDFDocumentBuilder builder;
    builder.appendPage(QRectF(0, 0, 300, 300));
    QPointer<RetirableToolsView> view = new RetirableToolsView(builder.build());
    PDFDrawWidgetProxy* proxy = view->widget->getDrawWidgetProxy();
    PDFToolManager* tools = view->tools;

    QObject* part = new QObject();
    QPointer<CountingTool> tool = new CountingTool(proxy, part);
    QPointer<PDFPickTool> pickTool = new PDFPickTool(proxy, PDFPickTool::Mode::Points, part);
    tools->addTool(tool);
    tools->addTool(pickTool);
    QCOMPARE(PDFDeferredDeletion::getConnectionCount(pickTool), 2);
    if (isActive)
    {
        tools->setActiveTool(tool);
        view->target()->grab();
        QVERIFY(tool->drawCount > 0);
    }

    QSignalSpy activeToolChanges(tools, &PDFToolManager::activeToolChanged);
    const int drawCount = tool->drawCount;
    PDFDeferredDeletion::retire(part);
    QVERIFY(tool);
    QCOMPARE(PDFDeferredDeletion::getConnectionCount(pickTool), 0);
    QVERIFY(!tools->getActiveTool());
    QCOMPARE(activeToolChanges.count(), isActive ? 1 : 0);
    if (isActive)
    {
        QVERIFY(!activeToolChanges.last().at(0).value<PDFWidgetTool*>());
    }

    // The view lives on: it draws and takes the input without the retired tool
    view->target()->grab();
    RetirableToolsView::click(view, view->device(QPointF(100, 100)));
    QCOMPARE(tool->drawCount, drawCount);
    QCOMPARE(tool->moveCount, 0);
    tools->setActiveTool(PDFToolManager::SelectTextTool);
    QCOMPARE(tools->getActiveTool(), static_cast<PDFWidgetTool*>(tools->getSelectTextTool()));
    activeToolChanges.clear();

    // The deletion says nothing more
    PDFDeferredDeletion::flush();
    QVERIFY(!tool);
    QVERIFY(!pickTool);
    QCOMPARE(activeToolChanges.count(), 0);
    view->widget->getDrawWidgetProxy()->zoom(2.0);
    tools->setDocument(PDFModifiedDocument());
    delete view.data();
}

void AnnotationToolsTest::managerRetiredAlone()
{
    // The other way round: the view is closed and two tools of its manager belong to somebody else. The retired
    // manager does not listen to them any more: it does not deactivate the one when the other is activated
    PDFDocumentBuilder builder;
    builder.appendPage(QRectF(0, 0, 300, 300));
    QPointer<RetirableToolsView> view = new RetirableToolsView(builder.build());
    QPointer<PDFToolManager> tools = view->tools;

    QObject part;
    CountingTool* tool = new CountingTool(view->widget->getDrawWidgetProxy(), &part);
    CountingTool* otherTool = new CountingTool(view->widget->getDrawWidgetProxy(), &part);
    tools->addTool(tool);
    tools->addTool(otherTool);
    tool->setActive(true);
    QCOMPARE(tools->getActiveTool(), static_cast<PDFWidgetTool*>(tool));

    PDFDeferredDeletion::retire(view);
    QVERIFY(tools);
    otherTool->setActive(true);
    QVERIFY(tool->isActive());

    // The tools outlive the view
    PDFDeferredDeletion::flush();
    QVERIFY(!tools);
    tool->setActive(false);
    otherTool->setActive(false);
}

void AnnotationToolsTest::retiredCanvasIsInert()
{
    // The automatic scrolling of the middle button and the smooth scrolling of the wheel run by timers of the draw widget:
    // retire stops them, the retired canvas does not move until it is deleted
    PDFDocumentBuilder builder;
    for (int i = 0; i < 6; ++i)
    {
        builder.appendPage(QRectF(0, 0, 300, 400));
    }
    QPointer<RetirableToolsView> view = new RetirableToolsView(builder.build());
    view->resize(800, 800);
    view->show();
    PDFDrawWidgetProxy* proxy = view->widget->getDrawWidgetProxy();
    proxy->zoom(1.5);
    proxy->goToPage(2);

    auto position = [proxy]() { return proxy->getSnapshot().items.front().rect.top() + 100000.0 * PDFReal(proxy->getSnapshot().items.front().pageIndex); };
    RetirableToolsView::mouse(view, QEvent::MouseButtonPress, QPoint(300, 300), Qt::MiddleButton, Qt::MiddleButton);
    RetirableToolsView::mouse(view, QEvent::MouseMove, QPoint(300, 700), Qt::NoButton, Qt::MiddleButton);
    const PDFReal start = position();
    QTRY_VERIFY(position() != start);

    // Eight notches at once: the smooth scrolling has most of its way before it, when the canvas is retired
    const QPointF wheelPosition(200, 200);
    QWheelEvent wheel(wheelPosition, view->target()->mapToGlobal(wheelPosition), QPoint(), QPoint(0, -960), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
    QCoreApplication::sendEvent(view->target(), &wheel);
    QVERIFY(view->hasActiveTimer());

    PDFDeferredDeletion::retire(view);
    QVERIFY(!view->hasActiveTimer());
    const PDFReal retired = position();
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < 100)
    {
        // Plain passes: at the level 0 they deliver the timers, not the deferred deletions
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    }
    QVERIFY(view);
    QCOMPARE(position(), retired);
    PDFDeferredDeletion::flush();
    QVERIFY(!view);
}

void AnnotationToolsTest::managersOutliveTheirProxy()
{
    // The widget dies before its managers (their common parent deletes the older child first): the managers
    // use the dead proxy no more, not in the change of their selection and not in their destructor
    TwoSquares squares;
    PDFCMSManager cms(nullptr);
    PDFWidget* widget = new PDFWidget(&cms, RendererEngine::QPainter, nullptr);
    std::unique_ptr<PDFWidgetAnnotationManager> annotations = std::make_unique<PDFWidgetAnnotationManager>(widget->getDrawWidgetProxy(), nullptr);
    std::unique_ptr<PDFWidgetFormManager> forms = std::make_unique<PDFWidgetFormManager>(widget->getDrawWidgetProxy(), nullptr);
    const PDFModifiedDocument modified(&squares.document, nullptr);
    widget->setDocument(modified, {});
    annotations->setDocument(modified);
    forms->setDocument(modified);
    annotations->setSelectedAnnotations({ squares.first });
    QVERIFY(annotations->hasSelection());

    delete widget;
    QVERIFY(!forms->getProxy());
    annotations->clearSelection();
    QVERIFY(!annotations->hasSelection());
    forms->setFocusToEditor(nullptr);
    annotations.reset();
    forms.reset();
}

void AnnotationToolsTest::viewClosedDuringDrag()
{
    // The drag of an annotation runs the only nested event loop of the library (QDrag::exec, a named exception):
    // a tab closed inside of it (a program of an assistant, the end of a load) is deleted there, below the
    // handler of the mouse. The platform offscreen has no drag loop, minimal has the one of Qt
#ifdef Q_OS_WIN
    const QString plugin = QStringLiteral("qminimal.dll");
#else
    const QString plugin = QStringLiteral("libqminimal.so");
#endif
    if (!QFileInfo::exists(QLibraryInfo::path(QLibraryInfo::PluginsPath) + QStringLiteral("/platforms/") + plugin))
    {
        QSKIP("The platform plugin minimal is not installed.");
    }

    QTemporaryDir folder;
    QVERIFY(folder.isValid());
    const QString resultPath = folder.filePath(QStringLiteral("result.txt"));
    QProcess process;
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("minimal"));
    environment.insert(QStringLiteral("PDF4QT_TEST_DRAG_LOOP"), QStringLiteral("1"));
    process.setProcessEnvironment(environment);
    process.start(QCoreApplication::applicationFilePath(), { QStringLiteral("viewClosedDuringDragLoop"), QStringLiteral("-o"), resultPath + QStringLiteral(",txt") });
    QVERIFY(process.waitForFinished(120000));
    QFile result(resultPath);
    QVERIFY(result.open(QIODevice::ReadOnly));
    const QByteArray output = result.readAll();
    QVERIFY2(process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0, output.constData());
    QVERIFY2(output.contains("the view was deleted inside of the drag"), output.constData());
}

void AnnotationToolsTest::viewClosedDuringDragLoop()
{
    if (qEnvironmentVariableIsEmpty("PDF4QT_TEST_DRAG_LOOP"))
    {
        QSKIP("Run by viewClosedDuringDrag in its own process.");
    }

    TwoSquares squares;
    QPointer<RetirableToolsView> view = new RetirableToolsView(squares.document);
    view->resize(800, 800);
    view->show();
    view->annotations->setSelectedAnnotations({ squares.first });
    const QPoint start = view->device(QPointF(80, 70));

    // Closed from a timer inside of the drag loop; the drag ends by Escape, when the view is gone
    bool isInsideDrag = false;
    bool isDeletedInsideDrag = false;
    QWidget other;
    other.show();
    QTimer closeTimer;
    closeTimer.setInterval(20);
    QObject::connect(&closeTimer, &QTimer::timeout, &closeTimer, [&]()
    {
        if (view && !PDFDeferredDeletion::isRetired(view))
        {
            if (view->findChild<QDrag*>())
            {
                isInsideDrag = true;
                PDFDeferredDeletion::retire(view);
            }
            return;
        }
        closeTimer.stop();
        isDeletedInsideDrag = view.isNull();
        QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        QCoreApplication::sendEvent(other.windowHandle(), &escape);
    });
    closeTimer.start();

    RetirableToolsView::mouse(view, QEvent::MouseButtonPress, start, Qt::LeftButton, Qt::LeftButton);
    for (int i = 1; i <= 5 && view; ++i)
    {
        RetirableToolsView::mouse(view, QEvent::MouseMove, start + QPoint(10 * i, 0), Qt::NoButton, Qt::LeftButton);
    }
    if (view)
    {
        // Over its page the annotation is moved by the view, the drag begins beside of the page
        RetirableToolsView::mouse(view, QEvent::MouseMove, QPoint(-20, -20), Qt::NoButton, Qt::LeftButton);
    }
    QVERIFY(isInsideDrag);
    QVERIFY(isDeletedInsideDrag);
    QVERIFY(!view);
    qInfo("the view was deleted inside of the drag");
}

void AnnotationToolsTest::liveMove()
{
    // A moved annotation is drawn at its new place, while the button is pressed; the release is one change of
    // the document, Escape is none, Ctrl copies
    TwoSquares squares;
    ToolsFixture fixture(squares.document);
    fixture.annotations.setSelectedAnnotations({ squares.first });
    const QPoint start = fixture.device(QPointF(80, 70));
    const QPoint end = fixture.device(QPointF(80, 170));
    const QRectF before = PDFAnnotation::parse(&fixture.document->getStorage(), squares.first)->getRectangle();
    const QPoint inside = fixture.device(before.center() + QPointF(0, 100));
    const QRect target(inside - QPoint(25, 25), QSize(50, 50));
    const int emptyPixels = ToolsFixture::countDrawn(fixture.drawMarkers().copy(target));

    auto drag = [&](Qt::KeyboardModifiers modifiers)
    {
        fixture.mouse(QEvent::MouseButtonPress, start, Qt::LeftButton, Qt::LeftButton);
        for (int i = 1; i <= 10; ++i)
        {
            fixture.mouse(QEvent::MouseMove, start + (end - start) * i / 10, Qt::NoButton, Qt::LeftButton, Qt::ShiftModifier | modifiers);
        }
    };

    drag(Qt::NoModifier);
    QCOMPARE(fixture.modificationCount, 0);
    QVERIFY(ToolsFixture::countDrawn(fixture.drawMarkers().copy(target)) > emptyPixels);
    QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    fixture.annotations.keyPressEvent(fixture.target(), &escape);
    QVERIFY(escape.isAccepted());
    QCOMPARE(ToolsFixture::countDrawn(fixture.drawMarkers().copy(target)), emptyPixels);
    fixture.mouse(QEvent::MouseButtonRelease, end, Qt::LeftButton, Qt::NoButton);
    QCOMPARE(fixture.modificationCount, 0);

    // The right button and a lost release (a menu took it) cancel the move too
    drag(Qt::NoModifier);
    fixture.mouse(QEvent::MouseButtonPress, end, Qt::RightButton, Qt::LeftButton | Qt::RightButton);
    QCOMPARE(ToolsFixture::countDrawn(fixture.drawMarkers().copy(target)), emptyPixels);
    fixture.mouse(QEvent::MouseButtonRelease, end, Qt::LeftButton, Qt::NoButton);
    QCOMPARE(fixture.modificationCount, 0);
    drag(Qt::NoModifier);
    fixture.mouse(QEvent::MouseMove, end + QPoint(5, 0), Qt::NoButton, Qt::NoButton);
    QCOMPARE(ToolsFixture::countDrawn(fixture.drawMarkers().copy(target)), emptyPixels);
    fixture.mouse(QEvent::MouseButtonRelease, end, Qt::LeftButton, Qt::NoButton);
    QCOMPARE(fixture.modificationCount, 0);

    drag(Qt::NoModifier);
    fixture.mouse(QEvent::MouseButtonRelease, end, Qt::LeftButton, Qt::NoButton, Qt::ShiftModifier);
    QCOMPARE(fixture.modificationCount, 1);
    const QRectF after = PDFAnnotation::parse(&fixture.document->getStorage(), squares.first)->getRectangle();
    QVERIFY(qAbs(after.top() - before.top() - 100.0) < 1.0);
    QVERIFY(qAbs(after.left() - before.left()) < 1.0);
    QCOMPARE(after.size(), before.size());

    // The same gesture again works (no state is left) and a copy keeps the original
    const size_t count = fixture.pageAnnotations().size();
    fixture.mouse(QEvent::MouseButtonPress, end, Qt::LeftButton, Qt::LeftButton);
    fixture.mouse(QEvent::MouseMove, (start + end) / 2, Qt::NoButton, Qt::LeftButton, Qt::ControlModifier | Qt::ShiftModifier);
    fixture.mouse(QEvent::MouseMove, start, Qt::NoButton, Qt::LeftButton, Qt::ControlModifier | Qt::ShiftModifier);
    fixture.mouse(QEvent::MouseButtonRelease, start, Qt::LeftButton, Qt::NoButton, Qt::ControlModifier | Qt::ShiftModifier);
    QCOMPARE(fixture.modificationCount, 2);
    QCOMPARE(fixture.pageAnnotations().size(), count + 1);
}

void AnnotationToolsTest::liveMoveCallout()
{
    // The text box of a callout is moved, the tip of its line stays, the preview shows the stretched line
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 300, 300));
    const PDFObjectReference annotation = builder.createAnnotationFreeText(page, QRectF(150, 150, 80, 30), QStringLiteral("T"), QString(), QStringLiteral("Text"), TextAlignment(Qt::AlignLeft));
    ToolsFixture fixture(builder.build());
    fixture.annotations.setSelectedAnnotations({ annotation });
    QVERIFY(fixture.annotations.addAnnotationCalloutLine(annotation, QPointF(40, 40)));
    fixture.modificationCount = 0;
    const auto points = [&]() { return PDFAnnotationManipulator::getEditablePoints(PDFAnnotation::parse(&fixture.document->getStorage(), annotation).data()).points; };
    const std::vector<QPointF> before = points();
    QVERIFY(before.size() >= 2);
    const QRectF boxBefore = PDFAnnotationManipulator::getFreeTextRectangle(&fixture.document->getStorage(), annotation);

    const QPoint start = fixture.device(boxBefore.center());
    const QPoint end = fixture.device(boxBefore.center() + QPointF(0, 80));
    fixture.mouse(QEvent::MouseButtonPress, start, Qt::LeftButton, Qt::LeftButton);
    fixture.mouse(QEvent::MouseMove, (start + end) / 2, Qt::NoButton, Qt::LeftButton, Qt::ShiftModifier);
    fixture.mouse(QEvent::MouseMove, end, Qt::NoButton, Qt::LeftButton, Qt::ShiftModifier);

    // The middle of the last part of the moved line
    const QPointF movedStart = before.size() == 2 ? before[0] : before[1] + QPointF(0, 80);
    const QPoint middle = fixture.device((movedStart + before.back() + QPointF(0, 80)) / 2);
    QVERIFY(ToolsFixture::countDrawn(fixture.drawMarkers().copy(QRect(middle - QPoint(3, 3), QSize(7, 7)))) > 0);
    const QPoint text = fixture.device(boxBefore.center() + QPointF(0, 80));
    const int boxWidth = qRound(80 * fixture.pageToDevice().m11()) - 8;
    QVERIFY(ToolsFixture::countDrawn(fixture.drawMarkers().copy(QRect(text - QPoint(boxWidth / 2, 20), QSize(boxWidth, 40)))) > 0);

    fixture.mouse(QEvent::MouseButtonRelease, end, Qt::LeftButton, Qt::NoButton, Qt::ShiftModifier);
    QCOMPARE(fixture.modificationCount, 1);
    const std::vector<QPointF> after = points();
    QCOMPARE(after.size(), before.size());
    QVERIFY(QLineF(after.front(), before.front()).length() < 0.01);
    QVERIFY(QLineF(after.back(), before.back() + QPointF(0, 80)).length() < 1.0);

    // With Alt the whole annotation is moved, also the tip
    const QPoint wholeStart = fixture.device(boxBefore.center() + QPointF(0, 80));
    const QPoint wholeEnd = fixture.device(boxBefore.center() + QPointF(0, 50));
    fixture.mouse(QEvent::MouseButtonPress, wholeStart, Qt::LeftButton, Qt::LeftButton, Qt::AltModifier);
    fixture.mouse(QEvent::MouseMove, (wholeStart + wholeEnd) / 2, Qt::NoButton, Qt::LeftButton, Qt::AltModifier | Qt::ShiftModifier);
    fixture.mouse(QEvent::MouseMove, wholeEnd, Qt::NoButton, Qt::LeftButton, Qt::AltModifier | Qt::ShiftModifier);
    fixture.mouse(QEvent::MouseButtonRelease, wholeEnd, Qt::LeftButton, Qt::NoButton, Qt::AltModifier | Qt::ShiftModifier);
    QCOMPARE(fixture.modificationCount, 2);
    const std::vector<QPointF> whole = points();
    QCOMPARE(whole.size(), before.size());
    QVERIFY(QLineF(whole.front(), before.front() - QPointF(0, 30)).length() < 1.0);
    QVERIFY(QLineF(whole.back(), before.back() + QPointF(0, 50)).length() < 1.5);
}

void AnnotationToolsTest::reviewHighlightedAnnotation()
{
    // The application outlines an annotation of its chooser of overlapping annotations
    TwoSquares squares;
    ToolsFixture fixture(squares.document);
    PDFWidgetAnnotationManager& annotations = fixture.annotations;
    PDFViewColors colors = PDFViewColors::getDefaultColors();
    colors.annotationSelection = QColor(10, 200, 30);
    fixture.proxy()->setViewColors(colors);

    QCOMPARE(ToolsFixture::countDrawn(fixture.drawMarkers()), 0);
    annotations.setHighlightedAnnotation(squares.first);
    QCOMPARE(annotations.getHighlightedAnnotation(), squares.first);
    const QImage image = fixture.drawMarkers();
    QVERIFY(ToolsFixture::countColor(image, colors.annotationSelection) > 100);

    // Only the outline: the inside of the annotation is not filled
    const QPoint inside = fixture.device(QPointF(80, 70));
    QCOMPARE(qAlpha(image.pixel(inside)), 0);

    // A selected annotation is not outlined twice, an invalid reference removes it
    annotations.setSelectedAnnotations({ squares.first });
    const int selectedPixels = ToolsFixture::countDrawn(fixture.drawMarkers());
    annotations.setHighlightedAnnotation(PDFObjectReference());
    QCOMPARE(ToolsFixture::countDrawn(fixture.drawMarkers()), selectedPixels);
    annotations.clearSelection();
    QCOMPARE(ToolsFixture::countDrawn(fixture.drawMarkers()), 0);

    // A reference of no annotation of the document draws nothing
    annotations.setHighlightedAnnotation(PDFObjectReference(100000, 0));
    QCOMPARE(ToolsFixture::countDrawn(fixture.drawMarkers()), 0);
}

void AnnotationToolsTest::reviewSpecificationShapeTypes()
{
    // Owner (O20): the rectangle tool creates a Square, the freehand tool an Ink
    FakeStyleStorage styleStorage;
    StyleStorageGuard storageGuard(&styleStorage);

    PDFDocumentBuilder builder;
    builder.appendPage(QRectF(0, 0, 300, 300));
    ToolsFixture fixture(builder.build());
    PDFDrawWidgetProxy* proxy = fixture.proxy();
    PDFToolManager* tools = &fixture.tools;

    PDFCreateLineTypeTool* rectangle = fixture.addTool(new PDFCreateLineTypeTool(proxy, tools, PDFCreateLineTypeTool::Type::Rectangle, tools));
    AnnotationToolsTestHelper::setStyle(rectangle, &PDFAnnotationStyle::penWidth, PDFReal(4.0));
    AnnotationToolsTestHelper::setStyle(rectangle, &PDFAnnotationStyle::strokeColor, QColor(Qt::blue));
    AnnotationToolsTestHelper::setStyle(rectangle, &PDFAnnotationStyle::fillColor, QColor(Qt::yellow));
    tools->setActiveTool(rectangle);
    fixture.click(fixture.device(QPointF(100, 100)));
    fixture.click(fixture.device(QPointF(160, 140)));
    QCOMPARE(fixture.modificationCount, 1);

    PDFCreateFreehandCurveTool* freehand = fixture.addTool(new PDFCreateFreehandCurveTool(proxy, tools, tools));
    tools->setActiveTool(freehand);
    fixture.moveTo(fixture.device(QPointF(160, 200)));
    fixture.mouse(QEvent::MouseButtonPress, fixture.device(QPointF(160, 200)), Qt::LeftButton, Qt::LeftButton);
    fixture.mouse(QEvent::MouseMove, fixture.device(QPointF(180, 205)), Qt::NoButton, Qt::LeftButton);
    fixture.mouse(QEvent::MouseMove, fixture.device(QPointF(200, 210)), Qt::NoButton, Qt::LeftButton);
    fixture.mouse(QEvent::MouseButtonRelease, fixture.device(QPointF(220, 215)), Qt::LeftButton, Qt::NoButton);
    QCOMPARE(fixture.modificationCount, 2);
    tools->setActiveTool(nullptr);

    const std::vector<PDFObjectReference> annotations = fixture.pageAnnotations();
    QCOMPARE(annotations.size(), size_t(2));
    const PDFAnnotationPtr shape = PDFAnnotation::parse(&fixture.document->getStorage(), annotations[0]);
    const PDFAnnotationPtr curve = PDFAnnotation::parse(&fixture.document->getStorage(), annotations[1]);
    QVERIFY(shape && curve);
    QCOMPARE(shape->getType(), AnnotationType::Square);
    QCOMPARE(curve->getType(), AnnotationType::Ink);
    QVERIFY(fixture.entry(annotations[0], "AP").isDictionary());
    QVERIFY(fixture.entry(annotations[1], "AP").isDictionary());

    // The Square is the drawn rectangle; resized and moved by the handles (Box)
    const QRectF expected(100, 100, 60, 40);
    QVERIFY(AnnotationToolsTestHelper::fuzzyCompare(shape->getRectangle().normalized(), expected));
    const PDFAnnotationManipulator::Capabilities capabilities = PDFAnnotationManipulator::getCapabilities(shape.data());
    QVERIFY(capabilities.testFlag(PDFAnnotationManipulator::Move));
    QVERIFY(capabilities.testFlag(PDFAnnotationManipulator::Resize));
    QCOMPARE(fixture.entry(annotations[0], "IC").isArray(), true);

    // Its border of the width 4 is drawn whole inside of the rectangle (the
    // appearance stream is not cut by its bounding box)
    QImage image(300, 300, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::white);
    AnnotationDrawParameters parameters;
    {
        QPainter painter(&image);
        parameters.painter = &painter;
        parameters.annotation = shape.data();
        painter.setWorldTransform(QTransform(1, 0, 0, -1, 0, 300));
        shape->draw(parameters);
    }
    QVERIFY(AnnotationToolsTestHelper::fuzzyCompare(parameters.boundingRectangle, expected));
    const QColor border = image.pixelColor(QPoint(101, 300 - 120));
    const QColor outside = image.pixelColor(QPoint(98, 300 - 120));
    const QColor innerEdge = image.pixelColor(QPoint(103, 300 - 120));
    QVERIFY2(border.blue() > 200 && border.red() < 60, qPrintable(border.name()));
    QVERIFY2(innerEdge.blue() > 200 && innerEdge.red() < 60, qPrintable(innerEdge.name()));
    QCOMPARE(outside, QColor(Qt::white));

    // The Ink is one stroke through the points, moved and resized by its points
    const PDFInkAnnotation* ink = dynamic_cast<const PDFInkAnnotation*>(curve.data());
    QVERIFY(ink);
    // A straight drag is a line (PDFGeometryUtils::simplifyHandDrawnPolyline)
    QVERIFY(ink->getInkPath().elementCount() >= 2);
    QVERIFY(PDFAnnotationManipulator::getCapabilities(curve.data()).testFlag(PDFAnnotationManipulator::Move));
}

void AnnotationToolsTest::reviewInkStrokeSmooth()
{
    // An ink drawn by the freehand tool is a stroke through many close points. Every
    // segment was drawn as a quadratic curve bulging to the same side by an eighth of its
    // length, so the stroke was scalloped at the joins of the segments. The stroke goes
    // through the points smoothly now: points on a straight line give a straight band
    // of the width of the pen, points of a zigzag are all on the stroke, the ends are round.
    constexpr qreal SCALE = 4.0;
    constexpr qreal WIDTH = 2.0;
    QPolygonF straight;
    for (qreal x = 20.0; x <= 280.0; x += 10.0)
    {
        straight << QPointF(x, 150.0);
    }
    QPolygonF zigzag;
    for (int i = 0; i <= 26; ++i)
    {
        zigzag << QPointF(20.0 + i * 10.0, 60.0 + (i % 2 ? 6.0 : -6.0));
    }

    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 300, 300));
    const PDFObjectReference straightInk = builder.createAnnotationInk(page, Polygons{ straight }, WIDTH, Qt::black, QString(), QString(), QString());
    const PDFObjectReference zigzagInk = builder.createAnnotationInk(page, Polygons{ zigzag }, WIDTH, Qt::black, QString(), QString(), QString());
    const PDFDocument document = builder.build();

    auto render = [&document](PDFObjectReference reference, QRectF* boundingRectangle)
    {
        QImage image(int(300 * SCALE), int(300 * SCALE), QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::white);
        const PDFAnnotationPtr annotation = PDFAnnotation::parse(&document.getStorage(), reference);
        if (annotation)
        {
            QPainter painter(&image);
            painter.setRenderHint(QPainter::Antialiasing);
            painter.setWorldTransform(QTransform(SCALE, 0, 0, -SCALE, 0, 300 * SCALE));
            AnnotationDrawParameters parameters;
            parameters.painter = &painter;
            parameters.annotation = annotation.data();
            annotation->draw(parameters);
            *boundingRectangle = parameters.boundingRectangle;
        }
        return image;
    };
    auto isDark = [](const QImage& image, int x, int y)
    {
        return x >= 0 && y >= 0 && x < image.width() && y < image.height() && qGray(image.pixel(x, y)) < 128;
    };

    // Straight: every column between the points has a band of the width of the pen at
    // the line, nothing above or below it (the curves bulged 1.25 pt = 5 px)
    QRectF boundingRectangle;
    const QImage straightImage = render(straightInk, &boundingRectangle);
    const int lineY = int(150 * SCALE);
    for (int x = int(25 * SCALE); x < int(275 * SCALE); ++x)
    {
        int painted = 0;
        for (int y = lineY - 20; y <= lineY + 20; ++y)
        {
            if (isDark(straightImage, x, y))
            {
                ++painted;
                QVERIFY2(std::abs(y - lineY) <= int(WIDTH * SCALE / 2.0) + 1, qPrintable(QString("x %1, y %2").arg(x).arg(y)));
            }
        }
        QVERIFY2(painted >= int(WIDTH * SCALE) - 2, qPrintable(QString("x %1").arg(x)));
    }

    // The round end is beyond the last point by a half of the width (a flat cap is not)
    QVERIFY(isDark(straightImage, int((280.0 + WIDTH * 0.25) * SCALE), lineY));
    QVERIFY(boundingRectangle.contains(QRectF(20, 150 - WIDTH / 2.0, 260, WIDTH)));

    // Zigzag: the stroke goes through every point
    const QImage zigzagImage = render(zigzagInk, &boundingRectangle);
    for (const QPointF& point : zigzag)
    {
        QVERIFY2(isDark(zigzagImage, int(point.x() * SCALE), int((300.0 - point.y()) * SCALE)), qPrintable(QString("%1 %2").arg(point.x()).arg(point.y())));
    }
}

void AnnotationToolsTest::inkPathDrawnByThreads()
{
    // An ink with the entry Path of PDF 2.0 (curves) is drawn as its path. The parsed
    // annotation is shared by the threads, which compile the pages; QPainter writes caches
    // into the data of a drawn QPainterPath (QPainterPathPrivate::vectorPath), so the
    // member path must never be drawn itself - the threads start at once on a fresh
    // annotation in every round (a race is a leak or a double free under ASan / valgrind)
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 300, 300));
    const PDFObjectReference ink = builder.createAnnotationInk(page, Polygons{ QPolygonF({ QPointF(20, 20), QPointF(280, 280) }) }, 2.0, Qt::black, QString(), QString(), QString());
    {
        PDFObjectFactory factory;
        factory.beginDictionary();
        factory.beginDictionaryItem("Path");
        factory.beginArray();
        factory << std::vector<PDFReal>{ 20, 150 };
        factory << std::vector<PDFReal>{ 80, 280, 220, 20, 280, 150 };
        factory << std::vector<PDFReal>{ 150, 280 };
        factory.endArray();
        factory.endDictionaryItem();
        factory.endDictionary();
        builder.mergeTo(ink, factory.takeObject());
    }
    const PDFDocument document = builder.build();

    constexpr int THREAD_COUNT = 8;
    constexpr int ROUND_COUNT = 50;
    std::atomic<int> paintedThreads{ 0 };
    for (int round = 0; round < ROUND_COUNT; ++round)
    {
        const PDFAnnotationPtr annotation = PDFAnnotation::parse(&document.getStorage(), ink);
        QVERIFY(annotation && annotation->getType() == AnnotationType::Ink);

        std::atomic<int> waiting{ THREAD_COUNT };
        std::vector<std::thread> threads;
        for (int i = 0; i < THREAD_COUNT; ++i)
        {
            threads.emplace_back([&annotation, &waiting, &paintedThreads]()
            {
                QImage image(300, 300, QImage::Format_ARGB32_Premultiplied);
                image.fill(Qt::white);
                QPainter painter(&image);
                painter.setRenderHint(QPainter::Antialiasing);
                painter.setWorldTransform(QTransform(1, 0, 0, -1, 0, 300));
                AnnotationDrawParameters parameters;
                parameters.painter = &painter;
                parameters.annotation = annotation.data();

                --waiting;
                while (waiting.load() > 0)
                {
                    std::this_thread::yield();
                }
                annotation->draw(parameters);
                painter.end();

                // The curve passes the middle of the page
                if (qGray(image.pixel(150, 150)) < 128 || qGray(image.pixel(150, 151)) < 128 || qGray(image.pixel(150, 149)) < 128)
                {
                    ++paintedThreads;
                }
            });
        }
        for (std::thread& thread : threads)
        {
            thread.join();
        }
    }
    QCOMPARE(paintedThreads.load(), THREAD_COUNT * ROUND_COUNT);
}

void AnnotationToolsTest::reviewInkMouseStrokes()
{
    // Strokes of the freehand tool (an Ink) drawn by the mouse the
    // way a hand moves: integer pixels of the widget, slow staircases with duplicate points
    // and jitter, a fast stroke of long and short segments, a sharp turn and a small loop,
    // at the zoom 100 % and 300 %. The uniform Catmull-Rom spline overshot between a short
    // and a long segment and made a loop at a duplicate point (little arcs beside the hand
    // movement). Every painted pixel of the preview while drawing, of the created annotation
    // drawn through its appearance stream and of the annotation drawn without it lies within
    // a half of the pen width + 1.5 px of the polyline of the mouse positions, the stroke
    // covers the polyline, nothing is filled and the preview equals the result.
    // The helpers with hostile input: nothing, non finite points, no size of a pixel,
    // a slow movement in steps below a half of a pixel is not lost
    FakeStyleStorage styleStorage;
    StyleStorageGuard storageGuard(&styleStorage);

    const qreal nan = std::numeric_limits<qreal>::quiet_NaN();
    QVERIFY(PDFGeometryUtils::simplifyHandDrawnPolyline({}, 1.0).empty());
    QVERIFY(PDFGeometryUtils::createSmoothCurve({}).isEmpty());
    QCOMPARE(PDFGeometryUtils::simplifyHandDrawnPolyline({ QPointF(nan, 0), QPointF(1, 1), QPointF(2, nan), QPointF(1, 1), QPointF(3, 1) }, nan),
             std::vector<QPointF>({ QPointF(1, 1), QPointF(3, 1) }));
    QCOMPARE(PDFGeometryUtils::createSmoothCurve({ QPointF(2, 2), QPointF(nan, 1) }).elementCount(), 2);
    std::vector<QPointF> drift;
    for (int i = 0; i <= 100; ++i)
    {
        drift.emplace_back(i * 0.3, 0.0);
    }
    const std::vector<QPointF> driftResult = PDFGeometryUtils::simplifyHandDrawnPolyline(drift, 1.0);
    QCOMPARE(driftResult.front(), QPointF(0, 0));
    QCOMPARE(driftResult.back(), QPointF(30, 0));

    // Each stroke is an ideal movement of the hand (dense points) and the positions of
    // the mouse sampled from it (whole pixels)
    using Stroke = std::vector<QPoint>;
    struct MouseStroke
    {
        QString name;
        std::vector<QPointF> ideal;
        Stroke mouse;
    };
    std::vector<MouseStroke> mouseStrokes;
    quint32 seed = 12345;
    auto jitter = [&seed]()
    {
        seed = seed * 1664525u + 1013904223u;
        return int((seed >> 16) % 3) - 1;
    };
    auto addLine = [](std::vector<QPointF>& points, QPointF from, QPointF to, qreal step)
    {
        const int count = std::max(1, qRound(QLineF(from, to).length() / step));
        for (int i = (points.empty() ? 0 : 1); i <= count; ++i)
        {
            points.push_back(from + (to - from) * (qreal(i) / count));
        }
    };
    auto rounded = [](const std::vector<QPointF>& points)
    {
        Stroke stroke;
        for (const QPointF& point : points)
        {
            stroke.push_back(point.toPoint());
        }
        return stroke;
    };

    // Slow shallow line - a staircase of single pixels, every third point twice
    {
        MouseStroke stroke{ QStringLiteral("slow line"), {}, {} };
        addLine(stroke.ideal, QPointF(10, 15), QPointF(210, 45), 0.25);
        for (int x = 10; x <= 210; ++x)
        {
            const QPoint point(x, qRound(15 + 0.15 * (x - 10)));
            stroke.mouse.push_back(point);
            if (x % 3 == 0)
            {
                stroke.mouse.push_back(point);
            }
        }
        mouseStrokes.push_back(stroke);
    }

    // Slow arc with the jitter of the hand
    {
        MouseStroke stroke{ QStringLiteral("slow arc"), {}, {} };
        auto arcPoint = [](qreal angle) { return QPointF(110.0 + 70.0 * std::cos(qDegreesToRadians(angle)), 120.0 + 70.0 * std::sin(qDegreesToRadians(angle))); };
        for (qreal angle = 200.0; angle <= 340.0 + 0.01; angle += 0.2)
        {
            stroke.ideal.push_back(arcPoint(angle));
        }
        int index = 0;
        for (qreal angle = 200.0; angle <= 340.0 + 0.01; angle += 1.2, ++index)
        {
            QPoint point = arcPoint(angle).toPoint();
            if (index % 4 == 0)
            {
                point += QPoint(jitter(), jitter());
            }
            stroke.mouse.push_back(point);
        }
        mouseStrokes.push_back(stroke);
    }

    // Fast wave - long and short segments mixed
    {
        MouseStroke stroke{ QStringLiteral("fast wave"), {}, {} };
        auto wavePoint = [](qreal x) { return QPointF(x, 130.0 + 14.0 * std::sin(x / 22.0)); };
        for (qreal x = 10.0; x <= 210.0; x += 0.25)
        {
            stroke.ideal.push_back(wavePoint(x));
        }
        int index = 0;
        for (qreal x = 10.0; x <= 210.0; x += (index++ % 2) ? 2.0 : 17.0)
        {
            stroke.mouse.push_back(wavePoint(x).toPoint());
        }
        mouseStrokes.push_back(stroke);
    }

    // Sharp turn
    {
        MouseStroke stroke{ QStringLiteral("sharp turn"), {}, {} };
        stroke.ideal = { QPointF(15, 165), QPointF(115, 175), QPointF(30, 205) };
        std::vector<QPointF> samples;
        addLine(samples, QPointF(15, 165), QPointF(115, 175), 3.0);
        addLine(samples, QPointF(115, 175), QPointF(30, 205), 3.0);
        stroke.mouse = rounded(samples);
        mouseStrokes.push_back(stroke);
    }

    // A small loop between two lines (radius 7 pixels)
    {
        MouseStroke stroke{ QStringLiteral("small loop"), {}, {} };
        auto loopPath = [&addLine](qreal step, qreal angleStep)
        {
            std::vector<QPointF> points;
            addLine(points, QPointF(135, 195), QPointF(175, 195), step);
            for (qreal angle = 90.0 - angleStep; angle >= 90.0 - 400.0; angle -= angleStep)
            {
                points.emplace_back(175.0 + 7.0 * std::cos(qDegreesToRadians(angle)), 188.0 + 7.0 * std::sin(qDegreesToRadians(angle)));
            }
            addLine(points, points.back(), QPointF(215, 195), step);
            return points;
        };
        stroke.ideal = loopPath(0.25, 0.5);
        stroke.mouse = rounded(loopPath(2.0, 8.0));
        mouseStrokes.push_back(stroke);
    }

    // Total turning of a polyline (degrees) - every small arc beside the movement of
    // the hand turns the stroke there and back
    auto turning = [](const std::vector<QPointF>& points)
    {
        qreal total = 0.0;
        qreal previousAngle = 0.0;
        bool hasPrevious = false;
        for (size_t i = 0; i + 1 < points.size(); ++i)
        {
            const QPointF direction = points[i + 1] - points[i];
            if (QPointF::dotProduct(direction, direction) < 1.0e-12)
            {
                continue;
            }
            const qreal angle = std::atan2(direction.y(), direction.x());
            if (hasPrevious)
            {
                qreal difference = angle - previousAngle;
                while (difference > M_PI)
                {
                    difference -= 2.0 * M_PI;
                }
                while (difference < -M_PI)
                {
                    difference += 2.0 * M_PI;
                }
                total += std::abs(difference);
            }
            previousAngle = angle;
            hasPrevious = true;
        }
        return qRadiansToDegrees(total);
    };
    auto flatten = [](const QPainterPath& path)
    {
        std::vector<QPointF> points;
        for (const QPolygonF& polygon : path.toSubpathPolygons())
        {
            points.insert(points.end(), polygon.begin(), polygon.end());
        }
        return points;
    };
    // The drawing of HEAD before the fix: a uniform Catmull-Rom spline through every position
    auto uniformCatmullRom = [](const std::vector<QPointF>& points)
    {
        QPainterPath path;
        path.moveTo(points.front());
        for (size_t i = 0; i + 1 < points.size(); ++i)
        {
            const QPointF& previous = points[i > 0 ? i - 1 : i];
            const QPointF& next = points[i + 2 < points.size() ? i + 2 : i + 1];
            path.cubicTo(points[i] + (points[i + 1] - previous) / 6.0, points[i + 1] - (next - points[i]) / 6.0, points[i + 1]);
        }
        return path;
    };

    std::vector<std::pair<QString, Stroke>> strokes;
    for (const MouseStroke& stroke : mouseStrokes)
    {
        strokes.emplace_back(stroke.name, stroke.mouse);
    }

    constexpr qreal WIDTH = 1.5;
    const QString screenshots = qEnvironmentVariable("PDF4QT_APP_SCREENSHOTS");
    auto isPainted = [](const QImage& image, int x, int y, int threshold)
    {
        return x >= 0 && y >= 0 && x < image.width() && y < image.height() && qGray(image.pixel(x, y)) < threshold;
    };
    auto distanceToPolyline = [](const QPointF& point, const Stroke& stroke, QPoint offset)
    {
        qreal distance = std::numeric_limits<qreal>::max();
        for (size_t i = 0; i < stroke.size(); ++i)
        {
            const QPointF a = stroke[i] + offset;
            const QPointF b = stroke[i + 1 < stroke.size() ? i + 1 : i] + offset;
            const QPointF ab = b - a;
            const qreal lengthSquared = QPointF::dotProduct(ab, ab);
            const qreal t = lengthSquared > 0.0 ? std::clamp(QPointF::dotProduct(point - a, ab) / lengthSquared, 0.0, 1.0) : 0.0;
            distance = std::min(distance, QLineF(point, a + ab * t).length());
        }
        return distance;
    };
    auto hasPaintedNear = [&isPainted](const QImage& image, QPointF point, qreal radius, int threshold)
    {
        const int r = int(std::ceil(radius));
        for (int y = int(point.y()) - r; y <= int(point.y()) + r; ++y)
        {
            for (int x = int(point.x()) - r; x <= int(point.x()) + r; ++x)
            {
                if (QLineF(point, QPointF(x + 0.5, y + 0.5)).length() <= radius && isPainted(image, x, y, threshold))
                {
                    return true;
                }
            }
        }
        return false;
    };

    // The failures are collected, so the pictures are written also for a failure
    QStringList failures;
    auto check = [&failures](bool condition, const QString& message)
    {
        if (!condition && failures.size() < 20)
        {
            failures << message;
        }
    };
    for (const qreal zoom : { 1.0, 3.0 })
    {
        PDFDocumentBuilder builder;
        builder.appendPage(QRectF(0, 0, 300, 300));
        ToolsFixture fixture(builder.build());
        PDFToolManager* tools = &fixture.tools;
        fixture.proxy()->zoom(zoom);
        PDFCreateFreehandCurveTool* freehand = fixture.addTool(new PDFCreateFreehandCurveTool(fixture.proxy(), tools, tools));
        AnnotationToolsTestHelper::setStyle(freehand, &PDFAnnotationStyle::penWidth, PDFReal(WIDTH));
        AnnotationToolsTestHelper::setStyle(freehand, &PDFAnnotationStyle::strokeColor, QColor(Qt::black));
        tools->setActiveTool(freehand);

        const QTransform pageToDevice = fixture.pageToDevice();
        const qreal scale = std::sqrt(std::abs(pageToDevice.determinant()));
        const qreal halfPen = WIDTH * scale / 2.0;
        const QRect visible = pageToDevice.mapRect(QRectF(0, 0, 300, 300)).toAlignedRect().intersected(fixture.target()->rect());
        QVERIFY2(visible.width() >= 240 && visible.height() >= 230, qPrintable(QString("%1 x %2").arg(visible.width()).arg(visible.height())));
        const QPoint origin = visible.topLeft() + QPoint(10, 10);

        auto newImage = [&fixture]()
        {
            QImage image(fixture.target()->size(), QImage::Format_ARGB32_Premultiplied);
            image.fill(Qt::white);
            return image;
        };
        auto renderPreview = [&]()
        {
            QImage image = newImage();
            QPainter painter(&image);
            painter.setRenderHint(QPainter::Antialiasing);
            PDFTextLayoutGetter getter(nullptr, 0);
            QList<PDFRenderError> errors;
            freehand->drawPage(&painter, 0, nullptr, getter, pageToDevice, PDFColorConvertor(), errors);
            painter.end();
            return image;
        };
        auto renderAppearance = [&]()
        {
            QImage image = newImage();
            QPainter painter(&image);
            painter.setRenderHint(QPainter::Antialiasing);
            PDFTextLayoutGetter getter(nullptr, 0);
            QList<PDFRenderError> errors;
            fixture.annotations.drawPage(&painter, 0, nullptr, getter, pageToDevice, PDFColorConvertor(), errors);
            painter.end();
            return image;
        };
        auto renderDirect = [&](PDFObjectReference reference)
        {
            QImage image = newImage();
            const PDFAnnotationPtr annotation = PDFAnnotation::parse(&fixture.document->getStorage(), reference);
            if (annotation)
            {
                QPainter painter(&image);
                painter.setRenderHint(QPainter::Antialiasing);
                painter.setWorldTransform(pageToDevice);
                AnnotationDrawParameters parameters;
                parameters.painter = &painter;
                parameters.annotation = annotation.data();
                annotation->draw(parameters);
            }
            return image;
        };

        QImage previews = newImage();
        QImage previousAppearance = renderAppearance();
        QImage directs = newImage();
        for (const auto& [name, stroke] : strokes)
        {
            fixture.moveTo(stroke.front() + origin);
            fixture.mouse(QEvent::MouseButtonPress, stroke.front() + origin, Qt::LeftButton, Qt::LeftButton);
            for (size_t i = 1; i < stroke.size(); ++i)
            {
                fixture.mouse(QEvent::MouseMove, stroke[i] + origin, Qt::NoButton, Qt::LeftButton);
            }
            const QImage preview = renderPreview();
            fixture.mouse(QEvent::MouseButtonRelease, stroke.back() + origin, Qt::LeftButton, Qt::NoButton);
            const std::vector<PDFObjectReference> annotations = fixture.pageAnnotations();
            QVERIFY(!annotations.empty());
            QVERIFY(fixture.entry(annotations.back(), "AP").isDictionary());

            // The new stroke of the appearance (the strokes do not overlap)
            const QImage allAppearance = renderAppearance();
            QImage appearance = newImage();
            for (int y = 0; y < appearance.height(); ++y)
            {
                for (int x = 0; x < appearance.width(); ++x)
                {
                    if (allAppearance.pixel(x, y) != previousAppearance.pixel(x, y))
                    {
                        appearance.setPixel(x, y, allAppearance.pixel(x, y));
                    }
                }
            }
            previousAppearance = allAppearance;
            const QImage direct = renderDirect(annotations.back());

            // No arcs beside the movement of the hand: the stroke turns as the hand
            {
                const auto mouseStroke = std::find_if(mouseStrokes.cbegin(), mouseStrokes.cend(), [&name](const MouseStroke& item) { return item.name == name; });
                QVERIFY(mouseStroke != mouseStrokes.cend());
                const PDFAnnotationPtr annotation = PDFAnnotation::parse(&fixture.document->getStorage(), annotations.back());
                const PDFInkAnnotation* ink = dynamic_cast<const PDFInkAnnotation*>(annotation.data());
                QVERIFY(ink);
                std::vector<QPointF> inkPoints;
                const QPainterPath& inkPath = ink->getInkPath();
                for (int i = 0; i < inkPath.elementCount(); ++i)
                {
                    inkPoints.emplace_back(inkPath.elementAt(i).x, inkPath.elementAt(i).y);
                }
                std::vector<QPointF> mousePoints;
                const QTransform deviceToPage = pageToDevice.inverted();
                for (const QPoint& point : stroke)
                {
                    mousePoints.push_back(deviceToPage.map(QPointF(point + origin)));
                }
                const qreal ideal = turning(mouseStroke->ideal);
                const qreal drawn = turning(flatten(PDFGeometryUtils::createSmoothCurve(inkPoints)));
                const qreal before = turning(flatten(uniformCatmullRom(mousePoints)));
                qInfo("%s at %d %%: the hand turns by %.0f degrees, the stroke by %.0f (%d points of %d positions), the uniform spline through the positions by %.0f",
                      qPrintable(name), int(zoom * 100), ideal, drawn, int(inkPoints.size()), int(stroke.size()), before);
                check(drawn <= ideal + 30.0, QString("%1 at %2 %: the stroke turns by %3 degrees, the hand by %4").arg(name).arg(zoom * 100.0).arg(drawn).arg(ideal));
                if (name.startsWith(QStringLiteral("slow")))
                {
                    // The measure finds the arcs of the drawing before the fix
                    check(before > ideal + 90.0, QString("%1 at %2 %: the uniform spline turns by %3 degrees only").arg(name).arg(zoom * 100.0).arg(before));
                }
            }

            QRect bounds;
            for (const QPoint& point : stroke)
            {
                bounds |= QRect(point + origin, QSize(1, 1));
            }
            bounds.adjust(-30, -30, 30, 30);
            const std::array<std::pair<const char*, const QImage*>, 3> images = { { { "preview", &preview }, { "appearance", &appearance }, { "direct", &direct } } };
            for (const auto& [kind, image] : images)
            {
                const QString what = QString("%1 %2 at %3 %").arg(name, QString::fromLatin1(kind)).arg(zoom * 100.0);
                int painted = 0;
                for (int y = bounds.top(); y <= bounds.bottom(); ++y)
                {
                    for (int x = bounds.left(); x <= bounds.right(); ++x)
                    {
                        if (isPainted(*image, x, y, 200))
                        {
                            ++painted;
                            const qreal distance = distanceToPolyline(QPointF(x + 0.5, y + 0.5), stroke, origin);
                            check(distance <= halfPen + 1.5, (QString("%1: pixel %2 %3 is %4 px from the mouse path").arg(what).arg(x).arg(y).arg(distance)));
                        }
                    }
                }
                check(painted > 0, what + QStringLiteral(": nothing painted"));

                // The stroke covers the path of the mouse - no gap, no shortcut
                for (size_t i = 0; i + 1 < stroke.size(); ++i)
                {
                    const QPointF a = stroke[i] + origin;
                    const QPointF b = stroke[i + 1] + origin;
                    const int samples = std::max(1, int(QLineF(a, b).length()));
                    for (int j = 0; j <= samples; ++j)
                    {
                        const QPointF point = a + (b - a) * (qreal(j) / samples) + QPointF(0.5, 0.5);
                        check(hasPaintedNear(*image, point, halfPen + 1.5, 160), (QString("%1: nothing at %2 %3").arg(what).arg(point.x()).arg(point.y())));
                    }
                }
            }

            // The preview is the result
            for (int y = bounds.top(); y <= bounds.bottom(); ++y)
            {
                for (int x = bounds.left(); x <= bounds.right(); ++x)
                {
                    const QPointF center(x + 0.5, y + 0.5);
                    if (isPainted(preview, x, y, 128))
                    {
                        check(hasPaintedNear(appearance, center, 1.5, 200), (QString("%1 at %2 %: preview %3 %4 not in the result").arg(name).arg(zoom * 100.0).arg(x).arg(y)));
                    }
                    if (isPainted(appearance, x, y, 128))
                    {
                        check(hasPaintedNear(preview, center, 1.5, 200), (QString("%1 at %2 %: result %3 %4 not in the preview").arg(name).arg(zoom * 100.0).arg(x).arg(y)));
                    }
                }
            }

            QPainter previewPainter(&previews);
            previewPainter.setCompositionMode(QPainter::CompositionMode_Darken);
            previewPainter.drawImage(0, 0, preview);
            previewPainter.end();
            QPainter directPainter(&directs);
            directPainter.setCompositionMode(QPainter::CompositionMode_Darken);
            directPainter.drawImage(0, 0, direct);
            directPainter.end();
        }

        if (!screenshots.isEmpty())
        {
            // The strokes magnified 4 times with the path of the mouse in red
            const QRect area(origin - QPoint(10, 10), QSize(235, 225));
            auto save = [&](const QImage& image, const QString& kind)
            {
                QImage magnified = image.copy(area).scaled(area.size() * 4, Qt::IgnoreAspectRatio, Qt::FastTransformation).convertToFormat(QImage::Format_ARGB32);
                QPainter painter(&magnified);
                painter.setRenderHint(QPainter::Antialiasing);
                painter.setPen(QPen(QColor(255, 0, 0, 160), 1.0));
                for (const auto& [name, stroke] : strokes)
                {
                    QPolygonF polygon;
                    for (const QPoint& point : stroke)
                    {
                        polygon << (QPointF(point + origin - area.topLeft()) + QPointF(0.5, 0.5)) * 4.0;
                    }
                    painter.drawPolyline(polygon);
                }
                painter.end();
                image.copy(area).save(QString("%1/ink-%2-%3.png").arg(screenshots, kind).arg(int(zoom * 100)));
                magnified.save(QString("%1/ink-%2-%3-x4.png").arg(screenshots, kind).arg(int(zoom * 100)));
            };
            save(previews, QStringLiteral("preview"));
            save(previousAppearance, QStringLiteral("appearance"));
            save(directs, QStringLiteral("direct"));

            // The strokes drawn at this zoom viewed 3 times closer (appearance streams)
            QImage closer(area.size() * 3, QImage::Format_ARGB32);
            closer.fill(Qt::white);
            QPainter closerPainter(&closer);
            closerPainter.setRenderHint(QPainter::Antialiasing);
            PDFTextLayoutGetter getter(nullptr, 0);
            QList<PDFRenderError> errors;
            const QTransform closerMatrix = pageToDevice * QTransform::fromTranslate(-area.left(), -area.top()) * QTransform::fromScale(3.0, 3.0);
            fixture.annotations.drawPage(&closerPainter, 0, nullptr, getter, closerMatrix, PDFColorConvertor(), errors);
            closerPainter.end();
            closer.save(QString("%1/ink-appearance-%2-viewed-closer.png").arg(screenshots).arg(int(zoom * 100)));
        }
        tools->setActiveTool(nullptr);
    }
    QVERIFY2(failures.isEmpty(), qPrintable(failures.join(QStringLiteral("; "))));
}

void AnnotationToolsTest::reviewInteractionHitTestCost()
{
    // A page with 5000 annotations: every mouse move of the text tool with selectable
    // annotations asks PDFWidgetAnnotationManager::isInteractionAt, then the manager
    // updates its hover - one hit test of the annotations under the cursor is shared by
    // both in the dispatch of the move, and a rectangle is tested by its bounding box
    // before its path is made. The time of a move is printed (measured by the review).
    constexpr int COLUMNS = 70;
    constexpr int ROWS = 72;
    constexpr qreal CELL = 8.0;
    constexpr qreal SIZE = 6.0;
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, COLUMNS * CELL, ROWS * CELL));
    std::vector<PDFObjectReference> squares;
    for (int row = 0; row < ROWS && squares.size() < 5000; ++row)
    {
        for (int column = 0; column < COLUMNS && squares.size() < 5000; ++column)
        {
            squares.push_back(builder.createAnnotationSquare(page, QRectF(column * CELL + 1.0, row * CELL + 1.0, SIZE, SIZE), 0.5, Qt::yellow, Qt::black, QString(), QString(), QString()));
        }
    }
    ToolsFixture fixture(builder.build());
    PDFWidgetAnnotationManager& annotations = fixture.annotations;
    PDFSelectTextTool* textTool = fixture.tools.getSelectTextTool();
    QVERIFY(textTool);
    fixture.tools.setActiveTool(PDFToolManager::SelectTextTool);
    textTool->setAnnotationsSelectable(true);

    QElapsedTimer timer;
    timer.start();
    constexpr int MOVES = 400;
    int moves = 0;
    int onSquares = 0;
    int hovered = 0;
    int gaps = 0;
    for (int i = 0; i < MOVES; ++i)
    {
        const qreal x = (i % COLUMNS) * CELL + (i % 2 ? 4.0 : 0.4);
        const qreal y = ((i * 7) % ROWS) * CELL + (i % 2 ? 4.0 : 0.4);
        const QPoint position = fixture.device(QPointF(x, y));
        if (!fixture.target()->rect().adjusted(2, 2, -2, -2).contains(position))
        {
            continue;
        }
        ++moves;
        onSquares += (i % 2 && size_t(((i * 7) % ROWS) * COLUMNS + i % COLUMNS) < squares.size()) ? 1 : 0;
        fixture.moveTo(position);
        hovered += fixture.target()->cursor().shape() == Qt::SizeAllCursor ? 1 : 0;
        gaps += fixture.target()->cursor().shape() == Qt::ArrowCursor ? 1 : 0;
    }
    const qint64 elapsed = timer.nsecsElapsed();
    QVERIFY(moves > MOVES / 2);
    qInfo("%d annotations: %.3f ms per mouse move of the text tool with selectable annotations", int(squares.size()), double(elapsed) / 1.0e6 / moves);

    // The cursor of every move is that of its own position (the hover of the manager is
    // not one move late): a move to a gap after an annotation shows the arrow of the tool
    QCOMPARE(hovered, onSquares);
    QCOMPARE(gaps, moves - onSquares);

    // The cursor and the hit test follow the annotation under the cursor
    const QPoint onSquare = fixture.device(QPointF(CELL * 3 + 4.0, CELL * 5 + 4.0));
    const QPoint inGap = fixture.device(QPointF(CELL * 3 + 0.4, CELL * 5 + 0.4));
    QCOMPARE(annotations.getSelectableAnnotationsAt(onSquare), std::vector<PDFObjectReference>({ squares[5 * COLUMNS + 3] }));
    QVERIFY(annotations.getSelectableAnnotationsAt(inGap).empty());
    fixture.moveTo(onSquare);
    QCOMPARE(fixture.target()->cursor().shape(), Qt::SizeAllCursor);
    fixture.moveTo(inGap);
    QCOMPARE(fixture.target()->cursor().shape(), Qt::ArrowCursor);
    fixture.moveTo(onSquare);
    QCOMPARE(fixture.target()->cursor().shape(), Qt::SizeAllCursor);

    // A selected annotation is hit by its rectangle - the hit test of the move after the
    // selection is not the one of the move before it
    fixture.click(onSquare);
    QVERIFY(annotations.isAnnotationSelected(squares[5 * COLUMNS + 3]));
    fixture.moveTo(onSquare);
    QVERIFY(fixture.target()->cursor().shape() != Qt::ArrowCursor);
    QVERIFY(annotations.isInteractionAt(onSquare, Qt::NoModifier));
    fixture.key(Qt::Key_Escape);
    fixture.moveTo(inGap);
    QCOMPARE(fixture.target()->cursor().shape(), Qt::ArrowCursor);
    QVERIFY(!annotations.hasSelection());

}

void AnnotationToolsTest::reviewPickToolViewColors()
{
    // The cross and the snap points of the pick tools have the colors of the view; a view
    // without a color of the cross draws it by the difference to the page
    TwoSquares squares;
    ToolsFixture fixture(squares.document);
    PDFPickTool* pickTool = fixture.startPick(PDFPickTool::Mode::Rectangles);
    QVERIFY(pickTool->isActive());
    fixture.moveTo(fixture.device(QPointF(150, 100)));

    auto draw = [&fixture, pickTool]()
    {
        QImage image(800, 800, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::white);
        QPainter painter(&image);
        pickTool->drawPostRendering(&painter, image.rect());
        painter.end();
        return image;
    };

    const QColor cross(10, 200, 30);
    const QColor point(200, 10, 130);
    const QColor snapped(250, 140, 0);

    const QImage differenceImage = draw();
    QVERIFY(ToolsFixture::countDrawn(differenceImage) > 0);

    PDFViewColors colors = PDFViewColors::getDefaultColors();
    colors.pickCross = cross;
    colors.annotationPoint = point;
    colors.snapMarker = snapped;
    fixture.proxy()->setViewColors(colors);
    const QImage colorImage = draw();
    QVERIFY(ToolsFixture::countColor(colorImage, cross) > 10);
    QCOMPARE(ToolsFixture::countColor(differenceImage, cross), 0);
    fixture.tools.setActiveTool(nullptr);

    // The snap points (the corners of a page): the point under the mouse has its own color
    PDFSnapInfo info;
    info.addPageMediaBox(QRectF(100, 100, 200, 200));
    PDFSnapper snapper;
    snapper.setSnapPointPixelSize(10);
    snapper.addSnapInfo(0, QTransform(), info);
    auto drawPoints = [&snapper, &point, &snapped]()
    {
        QImage image(400, 400, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::white);
        QPainter painter(&image);
        snapper.drawSnapPoints(&painter, point, snapped);
        painter.end();
        return image;
    };
    const QImage points = drawPoints();
    QVERIFY(ToolsFixture::countColor(points, point, 40) > 0);
    QCOMPARE(ToolsFixture::countColor(points, snapped, 40), 0);
}

void AnnotationToolsTest::snapPointsOfRotatedPage_data()
{
    QTest::addColumn<int>("rotation");

    QTest::newRow("0") << int(PageRotation::None);
    QTest::newRow("90") << int(PageRotation::Rotate90);
    QTest::newRow("180") << int(PageRotation::Rotate180);
    QTest::newRow("270") << int(PageRotation::Rotate270);
}

void AnnotationToolsTest::snapPointsOfRotatedPage()
{
    // The mouse of a pick tool snaps to the corners, the middles of the edges and the center of the page as it is
    // displayed, whatever /Rotate the page has and wherever its media box starts (ISO 32000-2, 14.11.2 and Table 31).
    // The expected places come from the rectangle of the page in the view.
    QFETCH(int, rotation);

    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(20, 50, 200, 300));
    builder.setPageRotation(page, PageRotation(rotation));
    ToolsFixture fixture(builder.build());

    auto getCompiledPage = [&fixture]() -> const PDFPrecompiledPage*
    {
        fixture.widget.grab();
        const PDFWidgetSnapshot snapshot = fixture.proxy()->getSnapshot();
        const PDFWidgetSnapshot::SnapshotItem* item = snapshot.getPageSnapshot(0);
        return item ? item->compiledPage : nullptr;
    };
    QTRY_VERIFY(getCompiledPage());

    PDFPickTool* pickTool = fixture.startPick(PDFPickTool::Mode::Rectangles);
    QVERIFY(pickTool->isActive());

    const QRectF rect = fixture.proxy()->getSnapshot().getPageSnapshot(0)->rect;
    const bool isLandscape = rotation == int(PageRotation::Rotate90) || rotation == int(PageRotation::Rotate270);
    QCOMPARE(rect.width() > rect.height(), isLandscape);
    QVERIFY(qMin(rect.width(), rect.height()) > 100.0);

    for (const qreal x : { 0.0, 0.5, 1.0 })
    {
        for (const qreal y : { 0.0, 0.5, 1.0 })
        {
            const QPointF expected(rect.left() + x * rect.width(), rect.top() + y * rect.height());
            fixture.moveTo((expected + QPointF(4.0, -3.0)).toPoint());
            const QPointF snapped = pickTool->getSnappedPoint();
            QVERIFY2(QLineF(snapped, expected).length() < 0.01,
                     qPrintable(QStringLiteral("%1 x %2: snapped %3, %4, expected %5, %6").arg(x).arg(y).arg(snapped.x()).arg(snapped.y()).arg(expected.x()).arg(expected.y())));
        }
    }

    // A place without a point of the page: the mouse stays where it is
    const QPoint free = (rect.topLeft() + QPointF(0.25 * rect.width(), 0.25 * rect.height())).toPoint();
    fixture.moveTo(free);
    QCOMPARE(pickTool->getSnappedPoint(), QPointF(free));
}

void AnnotationToolsTest::reviewFreehandClickAndPreview()
{
    // Freehand (owner 2026-10-25): an Ink needs at least two
    // points of its stroke and a stroke past the drag distance - a click, also with a
    // jitter of the hand, creates nothing and no change of the document. The preview
    // keeps the simplified stroke: repaints without a new position of the mouse compute
    // nothing again (the times are printed)
    FakeStyleStorage styleStorage;
    StyleStorageGuard storageGuard(&styleStorage);

    PDFDocumentBuilder builder;
    builder.appendPage(QRectF(0, 0, 300, 300));
    ToolsFixture fixture(builder.build());
    PDFToolManager* tools = &fixture.tools;
    PDFCreateFreehandCurveTool* freehand = fixture.addTool(new PDFCreateFreehandCurveTool(fixture.proxy(), tools, tools));
    AnnotationToolsTestHelper::setStyle(freehand, &PDFAnnotationStyle::penWidth, PDFReal(1.5));
    AnnotationToolsTestHelper::setStyle(freehand, &PDFAnnotationStyle::strokeColor, QColor(Qt::black));
    tools->setActiveTool(freehand);
    const QPoint start = fixture.device(QPointF(50, 50));
    const int distance = QApplication::startDragDistance();

    // The preview of a long stroke: a repaint per new position (the stroke is computed
    // for it) and repaints without a new position
    const QTransform pageToDevice = fixture.pageToDevice();
    QImage image(fixture.target()->size(), QImage::Format_ARGB32_Premultiplied);
    auto renderPreview = [&]()
    {
        QPainter painter(&image);
        PDFTextLayoutGetter getter(nullptr, 0);
        QList<PDFRenderError> errors;
        freehand->drawPage(&painter, 0, nullptr, getter, pageToDevice, PDFColorConvertor(), errors);
    };
    const QPoint origin = fixture.device(QPointF(20, 150));
    QElapsedTimer timer;
    timer.start();
    fixture.mouse(QEvent::MouseButtonPress, origin, Qt::LeftButton, Qt::LeftButton);
    constexpr int POSITIONS = 3000;
    for (int i = 1; i < POSITIONS; ++i)
    {
        const QPoint position = origin + QPoint((i / 4) % 300, qRound(40.0 * std::sin(i / 50.0)));
        fixture.mouse(QEvent::MouseMove, position, Qt::NoButton, Qt::LeftButton);
        if (i % 10 == 0)
        {
            renderPreview();
        }
    }
    const qint64 drawing = timer.restart();
    for (int i = 0; i < 200; ++i)
    {
        renderPreview();
    }
    const qint64 repaints = timer.elapsed();
    qInfo("Freehand preview of %d positions: drawing with a repaint per 10 positions %lld ms, 200 repaints without a new position %lld ms", POSITIONS, drawing, repaints);
    fixture.mouse(QEvent::MouseButtonRelease, origin + QPoint(10, 0), Qt::LeftButton, Qt::NoButton);
    QCOMPARE(fixture.pageAnnotations().size(), size_t(1));
    QCOMPARE(fixture.modificationCount, 1);

    // Clicks: without a move, with a jitter of one pixel and back, with a jitter below
    // the drag distance
    const std::vector<std::vector<QPoint>> clicks = { { start, start }, { start, start + QPoint(1, 0), start + QPoint(1, 0) },
                                                      { start, start + QPoint(1, 1), start, start + QPoint(0, 1) },
                                                      { start, start + QPoint(distance - 1, 0), start + QPoint(distance - 1, 0) } };
    for (const std::vector<QPoint>& click : clicks)
    {
        fixture.moveTo(click.front());
        fixture.mouse(QEvent::MouseButtonPress, click.front(), Qt::LeftButton, Qt::LeftButton);
        for (size_t i = 1; i + 1 < click.size(); ++i)
        {
            fixture.mouse(QEvent::MouseMove, click[i], Qt::NoButton, Qt::LeftButton);
        }
        fixture.mouse(QEvent::MouseButtonRelease, click.back(), Qt::LeftButton, Qt::NoButton);
        QCOMPARE(fixture.pageAnnotations().size(), size_t(1));
        QCOMPARE(fixture.modificationCount, 1);
        QVERIFY(freehand->isActive());
    }

    // A short stroke of two points past the drag distance is an Ink
    fixture.mouse(QEvent::MouseButtonPress, start, Qt::LeftButton, Qt::LeftButton);
    fixture.mouse(QEvent::MouseButtonRelease, start + QPoint(distance + 4, 0), Qt::LeftButton, Qt::NoButton);
    QCOMPARE(fixture.pageAnnotations().size(), size_t(2));
    QCOMPARE(fixture.modificationCount, 2);
}

void AnnotationToolsTest::reviewCursorFollowsState()
{
    // The cursor of the draw widget follows the real state (owner 2026-10-25): its own
    // operation (the automatic scrolling of the middle button, the drag of the page)
    // wins over the cursor of the tools and of the annotation manager, the cursor of
    // the tool comes back at once after it, also when its release is lost
    TwoSquares squares;
    ToolsFixture fixture(squares.document);
    QWidget* target = fixture.target();
    const QPoint empty = fixture.device(QPointF(250, 60));
    const QPoint onSquare = fixture.device(QPointF(80, 70));
    QVERIFY(target->rect().contains(empty));
    QVERIFY(target->rect().contains(onSquare));
    auto shape = [target]() { return target->cursor().shape(); };
    auto press = [&fixture](QPoint position, Qt::MouseButton button) { fixture.mouse(QEvent::MouseButtonPress, position, button, button); };
    auto release = [&fixture](QPoint position, Qt::MouseButton button) { fixture.mouse(QEvent::MouseButtonRelease, position, button, Qt::NoButton); };
    auto drag = [&fixture](QPoint position) { fixture.mouse(QEvent::MouseMove, position, Qt::NoButton, Qt::LeftButton); };

    // No tool: the open hand, the movable annotation its own cursor
    fixture.moveTo(empty);
    QCOMPARE(shape(), Qt::OpenHandCursor);
    fixture.moveTo(onSquare);
    QCOMPARE(shape(), Qt::SizeAllCursor);

    // The drag of the page: the closed hand also over an annotation, the open hand after
    // the release; a lost release (a move without the button) ends the drag
    fixture.moveTo(empty);
    press(empty, Qt::LeftButton);
    QCOMPARE(shape(), Qt::ClosedHandCursor);
    drag(onSquare);
    QCOMPARE(shape(), Qt::ClosedHandCursor);
    release(onSquare, Qt::LeftButton);
    QCOMPARE(shape(), Qt::SizeAllCursor);
    fixture.moveTo(empty);
    press(empty, Qt::LeftButton);
    QCOMPARE(shape(), Qt::ClosedHandCursor);
    fixture.moveTo(empty);
    QCOMPARE(shape(), Qt::OpenHandCursor);
    QVERIFY(!fixture.annotations.hasSelection());

    // Select text: its cursor, the automatic scrolling shows its own cursor over the
    // text tool; no annotation is selectable by it
    fixture.tools.setActiveTool(PDFToolManager::SelectTextTool);
    PDFSelectTextTool* textTool = fixture.tools.getSelectTextTool();
    textTool->setAnnotationsSelectable(false);
    fixture.moveTo(empty);
    QCOMPARE(shape(), Qt::ArrowCursor);
    press(empty, Qt::MiddleButton);
    release(empty, Qt::MiddleButton);
    QCOMPARE(shape(), Qt::SizeAllCursor);
    fixture.moveTo(empty + QPoint(0, 1));
    QCOMPARE(shape(), Qt::SizeAllCursor);

    // The middle button again ends it - the cursor of the tool at once
    press(empty, Qt::MiddleButton);
    release(empty, Qt::MiddleButton);
    QCOMPARE(shape(), Qt::ArrowCursor);

    // Esc ends it before the tools (the text tool stays active, its shortcut override
    // keeps Esc from the shortcuts of the window)
    press(empty, Qt::MiddleButton);
    release(empty, Qt::MiddleButton);
    QKeyEvent overrideEvent(QEvent::ShortcutOverride, Qt::Key_Escape, Qt::NoModifier);
    overrideEvent.ignore();
    QCoreApplication::sendEvent(target, &overrideEvent);
    QVERIFY(overrideEvent.isAccepted());
    fixture.key(Qt::Key_Escape);
    QCOMPARE(shape(), Qt::ArrowCursor);
    QCOMPARE(fixture.tools.getActiveTool(), textTool);

    // A left press ends it and is no press of the tool (no text selection starts)
    press(empty, Qt::MiddleButton);
    release(empty, Qt::MiddleButton);
    press(empty, Qt::LeftButton);
    QCOMPARE(shape(), Qt::ArrowCursor);
    drag(empty + QPoint(0, 20));
    release(empty + QPoint(0, 20), Qt::LeftButton);
    QVERIFY(!textTool->hasSelection());
    QCOMPARE(shape(), Qt::ArrowCursor);

    // The loss of the focus (a popup, a dialog) and a hidden widget end it
    press(empty, Qt::MiddleButton);
    release(empty, Qt::MiddleButton);
    QFocusEvent focusOut(QEvent::FocusOut, Qt::PopupFocusReason);
    QCoreApplication::sendEvent(target, &focusOut);
    QCOMPARE(shape(), Qt::ArrowCursor);
    press(empty, Qt::MiddleButton);
    release(empty, Qt::MiddleButton);
    QCOMPARE(shape(), Qt::SizeAllCursor);
    QHideEvent hideEvent;
    QCoreApplication::sendEvent(target, &hideEvent);
    QCOMPARE(shape(), Qt::ArrowCursor);

    // A tool switched without a move of the mouse (a menu, a shortcut) shows its cursor
    fixture.tools.setActiveTool(PDFToolManager::ScreenshotTool);
    QTRY_COMPARE(shape(), Qt::BlankCursor);
    press(empty, Qt::MiddleButton);
    QCOMPARE(shape(), Qt::SizeAllCursor);
    press(empty, Qt::MiddleButton);
    QCOMPARE(shape(), Qt::BlankCursor);
    fixture.tools.setActiveTool(nullptr);
    QTRY_COMPARE(shape(), Qt::OpenHandCursor);

    // A selectable annotation, which cannot be moved (read only - a locked
    // document), shows the arrow: a press selects it, it does not pan the page
    fixture.annotations.setReadOnly(true);
    fixture.moveTo(onSquare);
    QCOMPARE(shape(), Qt::ArrowCursor);
    fixture.moveTo(empty);
    QCOMPARE(shape(), Qt::OpenHandCursor);
    fixture.tools.setActiveTool(PDFToolManager::SelectTextTool);
    textTool->setAnnotationsSelectable(true);
    fixture.moveTo(onSquare);
    QCOMPARE(shape(), Qt::ArrowCursor);
    textTool->setAnnotationsSelectable(false);
    fixture.annotations.setReadOnly(false);
}

void AnnotationToolsTest::exactPagePoints()
{
    // Owner 2026-10-25: the page point of a mouse position is exact in every engine tool
    // (PDFDrawWidgetProxy::getPageUnderPoint maps a QPointF - QTransform::map(QPoint) rounded
    // it to whole points of the page, a staircase of 4 pixels at the zoom 300 %): the
    // points of a pick tool, of a created annotation and the offset of a drag
    for (const PDFReal zoom : { 1.0, 3.0 })
    {
        PDFDocumentBuilder builder;
        const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 300, 300));
        const PDFObjectReference square = builder.createAnnotationSquare(page, QRectF(150, 150, 40, 40), 1.0, Qt::yellow, Qt::black, "Square", "Subject", "Contents");
        ToolsFixture fixture(builder.build());
        PDFDrawWidgetProxy* proxy = fixture.proxy();
        proxy->zoom(zoom);
        QCOMPARE(proxy->getZoom(), zoom);

        const QTransform deviceToPage = fixture.pageToDevice().inverted();
        const QRect viewport = fixture.target()->rect();
        auto exact = [&deviceToPage](QPoint pixel) { return deviceToPage.map(QPointF(pixel)); };
        auto isWhole = [](const QPointF& point) { return std::abs(point.x() - std::round(point.x())) < 0.01 && std::abs(point.y() - std::round(point.y())) < 0.01; };
        auto isSame = [](const QPointF& left, const QPointF& right) { return std::abs(left.x() - right.x()) < 1e-6 && std::abs(left.y() - right.y()) < 1e-6; };

        // The proxy: every pixel has its own page point, a pixel is a part of a point
        const QPoint first = fixture.device(QPointF(60.3, 260.2));
        const QPoint second = fixture.device(QPointF(110.6, 220.4));
        QVERIFY(viewport.contains(first) && viewport.contains(second));
        QVERIFY(!isWhole(exact(first)) && !isWhole(exact(second)));
        QPointF pagePoint;
        QCOMPARE(proxy->getPageUnderPoint(first, &pagePoint), PDFInteger(0));
        QVERIFY2(isSame(pagePoint, exact(first)), qPrintable(QString("%1 %2").arg(pagePoint.x()).arg(pagePoint.y())));
        QCOMPARE(proxy->getPageUnderPoint(QPointF(first) + QPointF(0.25, 0.5), &pagePoint), PDFInteger(0));
        QVERIFY(isSame(pagePoint, deviceToPage.map(QPointF(first) + QPointF(0.25, 0.5))));
        QPointF nextPagePoint;
        proxy->getPageUnderPoint(first + QPoint(1, 0), &nextPagePoint);
        QVERIFY(nextPagePoint.x() - exact(first).x() > 0.1 && nextPagePoint.x() - exact(first).x() < 1.0);

        // A pick tool (a rectangle - the callout, the link area, the redaction, ...)
        std::optional<QRectF> pickedRectangle;
        PDFPickTool* pickTool = fixture.startPick(PDFPickTool::Mode::Rectangles);
        QObject::connect(pickTool, &PDFPickTool::rectanglePicked, pickTool, [&pickedRectangle](PDFInteger, QRectF rectangle) { pickedRectangle = rectangle; });
        fixture.click(first);
        fixture.click(second);
        QVERIFY(pickedRectangle.has_value());
        const QRectF expectedRectangle = QRectF(exact(first), exact(second)).normalized();
        QVERIFY2(isSame(pickedRectangle->topLeft(), expectedRectangle.topLeft()) && isSame(pickedRectangle->bottomRight(), expectedRectangle.bottomRight()),
                 qPrintable(QString("%1 %2 %3 %4").arg(pickedRectangle->left()).arg(pickedRectangle->top()).arg(pickedRectangle->right()).arg(pickedRectangle->bottom())));
        fixture.tools.setActiveTool(nullptr);

        // A created annotation
        PDFCreateLineTypeTool* rectangleTool = fixture.addTool(new PDFCreateLineTypeTool(proxy, &fixture.tools, PDFCreateLineTypeTool::Type::Rectangle, &fixture.tools));
        fixture.tools.setActiveTool(rectangleTool);
        fixture.click(first);
        fixture.click(second);
        fixture.tools.setActiveTool(nullptr);
        QCOMPARE(fixture.modificationCount, 1);
        const std::vector<PDFObjectReference> created = fixture.pageAnnotations();
        QCOMPARE(created.size(), size_t(2));
        const PDFAnnotationPtr createdSquare = PDFAnnotation::parse(&fixture.document->getStorage(), created.back());
        QVERIFY(createdSquare);
        QCOMPARE(createdSquare->getType(), AnnotationType::Square);
        const QRectF createdRectangle = createdSquare->getRectangle().normalized();
        QVERIFY2(isSame(createdRectangle.topLeft(), expectedRectangle.topLeft()) && isSame(createdRectangle.bottomRight(), expectedRectangle.bottomRight()),
                 qPrintable(QString("%1 %2 %3 %4").arg(createdRectangle.left()).arg(createdRectangle.top()).arg(createdRectangle.right()).arg(createdRectangle.bottom())));

        // The drag of an annotation: moved exactly by the offset of the mouse (no snapping)
        const QPoint onSquare = fixture.device(QPointF(170.3, 170.6));
        fixture.annotations.setSelectedAnnotations({ square });
        fixture.moveTo(onSquare);
        fixture.mouse(QEvent::MouseButtonPress, onSquare, Qt::LeftButton, Qt::LeftButton);
        std::unique_ptr<QMimeData> dragData(fixture.annotations.createAnnotationDragData());
        QVERIFY(dragData);
        const QPoint target = onSquare + QPoint(7, -5);
        QVERIFY(fixture.annotations.handleAnnotationDrop(dragData.get(), target, Qt::MoveAction, false));
        fixture.mouse(QEvent::MouseButtonRelease, target, Qt::LeftButton, Qt::NoButton);
        QCOMPARE(fixture.modificationCount, 2);
        const PDFAnnotationPtr moved = PDFAnnotation::parse(&fixture.document->getStorage(), square);
        QVERIFY(moved);
        const QPointF offset = moved->getRectangle().normalized().topLeft() - QPointF(150, 150);
        const QPointF expectedOffset = exact(target) - exact(onSquare);
        QVERIFY(!isWhole(expectedOffset));
        QVERIFY2(isSame(offset, expectedOffset), qPrintable(QString("%1 %2 / %3 %4").arg(offset.x()).arg(offset.y()).arg(expectedOffset.x()).arg(expectedOffset.y())));
    }
}

QTEST_MAIN(AnnotationToolsTest)

#include "tst_annotationtoolstest.moc"
