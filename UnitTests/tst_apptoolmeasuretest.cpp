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

// The GUI of Measure (plan of step 7 of phase 2, 2.2, 4.8, 8; package P7): the frames of 2.2 by their ids, the
// snapping, the calibration, the presets, Save as Annotations as one step of Undo, measurements on more pages
// (FM-9 cancelled), a locked document and a document without bit 6.

#include "appasyncdialogs.h"
#include "apptoolshellfixture.h"
#include "toolkeystester.h"

#include "pdfannotation.h"
#include "pdfappannotationcontroller.h"
#include "pdfappcontext.h"
#include "pdfappdocument.h"
#include "pdfappdocumenttab.h"
#include "pdfappdocumentview.h"
#include "pdfappleaveflow.h"
#include "pdfapppassworddialog.h"
#include "pdfapptoolgui_measure.h"
#include "pdfapptoolparametermodel.h"
#include "pdfapptoolresultdialog.h"
#include "pdfapptooltoolbar.h"
#include "pdfapptoolundotarget.h"
#include "pdfdocumenttoolguiregistry.h"
#include "pdfdocumenttoolregistry.h"
#include "pdfdocumenttoolshell.h"
#include "pdfmeasurescalerepository.h"
#include "pdfrepositoryhelper.h"
#include "pdfblpainter.h"
#include "pdfsecurityhandler.h"

#include "pdfcomponentpanels.h"
#include "pdfcomponentdelegates.h"
#include "pdfcomponentrows.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumenttool_measure.h"
#include "pdffluentwidgets.h"
#include "pdfmessagebox.h"
#include "pdfobjectutils.h"
#include "pdfstylepainter.h"
#include "pdfthememanager.h"
#include "pdfwidgetstyle.h"
#include "pdfappmeasuredialogs.h"
#include "pdfapptoolpanelparts.h"
#include "pdfapptoolpanelpopup.h"
#include "pdfappworkspace.h"
#include "pdfcomponentbadges.h"
#include "pdfcomponentpainter.h"
#include "pdfapplifetimetokens.h"
#include "pdfdeferreddeletion.h"
#include "pdfdrawspacecontroller.h"
#include "pdfdrawwidget.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDir>
#include <QDoubleSpinBox>
#include <QLineEdit>
#include <QPainter>
#include <QtMath>
#include <QPointer>
#include <QPushButton>
#include <QTimer>
#include <QToolButton>
#include <QtTest>

#include <algorithm>
#include <functional>

using pdftest::AppDocumentSamples;
using pdftest::AppToolShellFixture;
using pdf::PDFAppMeasureDrawKind;
using pdf::PDFAppToolGUIMeasure;
using pdf::PDFDocumentToolShell;
using pdf::PDFMeasureKind;
using pdf::PDFMeasureScale;

/// Helpers of the cases
class MeasureGUITestHelper
{
public:
    MeasureGUITestHelper() = delete;

    static QString toolId() { return QString::fromLatin1(pdf::PDFDocumentToolMeasure::TOOL_ID); }

    // Two clicks measure a distance in the cases, which do not place the dimension line by the third click
    static inline bool keepsPlacement = false;

    /// Opens the file and Measure in its tab
    static PDFDocumentToolShell* open(AppToolShellFixture& fixture, const QString& filePath, pdf::PDFAppDocumentTab** openedTab = nullptr)
    {
        pdf::PDFAppDocumentTab* tab = fixture.open(filePath);
        if (!tab || !AppToolShellFixture::waitFor([tab]() { return tab->getDocument() && tab->getDocument()->isReady(); }))
        {
            return nullptr;
        }
        AppToolShellFixture::settle();
        if (openedTab)
        {
            *openedTab = tab;
        }
        PDFDocumentToolShell* shell = fixture.openTool(tab, toolId());
        AppToolShellFixture::settle();
        waitRead(shell ? qobject_cast<PDFAppToolGUIMeasure*>(shell->getGUI()) : nullptr);
        if (PDFAppToolGUIMeasure* measureGui = gui(shell); measureGui && !keepsPlacement)
        {
            measureGui->setPlacementEnabled(false);
        }
        return shell;
    }

    /// The job of the measurement annotations of the last version is done (review RS7CCORE L9: they are read in a
    /// worker thread)
    static bool waitRead(PDFAppToolGUIMeasure* gui)
    {
        QPointer<PDFAppToolGUIMeasure> guard(gui);
        const bool isDone = AppToolShellFixture::waitFor([&guard]() { return !guard || !guard->isReadingAnnotations(); });
        AppToolShellFixture::settle();
        return isDone;
    }

    /// The sample of 2 pages of the fixture (it has no /ID: it cannot be identified, 473:89712)
    static PDFDocumentToolShell* openSimple(AppToolShellFixture& fixture, pdf::PDFAppDocumentTab** openedTab = nullptr)
    {
        return open(fixture, AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Floor_Plan.pdf"), 2), openedTab);
    }

    static PDFAppToolGUIMeasure* gui(PDFDocumentToolShell* shell)
    {
        return shell ? qobject_cast<PDFAppToolGUIMeasure*>(shell->getGUI()) : nullptr;
    }

    /// A number format of Table 268: the label and the conversion factor
    static pdf::PDFObject numberFormat(const QString& label, pdf::PDFReal factor)
    {
        pdf::PDFObjectFactory factory;
        factory.beginDictionary();
        factory.beginDictionaryItem("Type");
        factory << pdf::WrapName("NumberFormat");
        factory.endDictionaryItem();
        factory.beginDictionaryItem("U");
        factory << label;
        factory.endDictionaryItem();
        factory.beginDictionaryItem("C");
        factory << factor;
        factory.endDictionaryItem();
        factory.endDictionary();
        return factory.takeObject();
    }

    /// /VP of one viewport over the page: a rectilinear measure, 1 point = \p millimetersPerPoint mm (12.9.2)
    static pdf::PDFObject viewports(pdf::PDFReal millimetersPerPoint, const QString& ratio)
    {
        pdf::PDFObjectFactory factory;
        factory.beginArray();
        factory.beginDictionary();
        factory.beginDictionaryItem("Type");
        factory << pdf::WrapName("Viewport");
        factory.endDictionaryItem();
        factory.beginDictionaryItem("BBox");
        factory << QRectF(0, 0, 595, 842);
        factory.endDictionaryItem();
        factory.beginDictionaryItem("Measure");
        factory.beginDictionary();
        factory.beginDictionaryItem("Type");
        factory << pdf::WrapName("Measure");
        factory.endDictionaryItem();
        factory.beginDictionaryItem("Subtype");
        factory << pdf::WrapName("RL");
        factory.endDictionaryItem();
        factory.beginDictionaryItem("R");
        factory << ratio;
        factory.endDictionaryItem();
        for (const char* key : { "X", "D", "A" })
        {
            factory.beginDictionaryItem(key);
            factory.beginArray();
            factory << (key[0] == 'X' ? numberFormat(QStringLiteral("mm"), millimetersPerPoint) : numberFormat(QStringLiteral("mm"), 1.0));
            factory.endArray();
            factory.endDictionaryItem();
        }
        factory.endDictionary();
        factory.endDictionaryItem();
        factory.endDictionary();
        factory.endArray();
        return factory.takeObject();
    }

    /// The certification of Table 257 with the permissions \p certification (a DocMDP signature dictionary)
    static void certify(pdf::PDFDocumentBuilder& builder, int certification)
    {
        pdf::PDFObjectFactory signature;
        signature.beginDictionary();
        signature.beginDictionaryItem("Type");
        signature << pdf::WrapName("Sig");
        signature.endDictionaryItem();
        signature.beginDictionaryItem("Reference");
        signature.beginArray();
        signature.beginDictionary();
        signature.beginDictionaryItem("TransformMethod");
        signature << pdf::WrapName("DocMDP");
        signature.endDictionaryItem();
        signature.beginDictionaryItem("TransformParams");
        signature.beginDictionary();
        signature.beginDictionaryItem("P");
        signature << pdf::PDFInteger(certification);
        signature.endDictionaryItem();
        signature.endDictionary();
        signature.endDictionaryItem();
        signature.endDictionary();
        signature.endArray();
        signature.endDictionaryItem();
        signature.endDictionary();
        const pdf::PDFObjectReference signatureReference = builder.addObject(signature.takeObject());

        pdf::PDFObjectFactory catalog;
        catalog.beginDictionary();
        catalog.beginDictionaryItem("Perms");
        catalog.beginDictionary();
        catalog.beginDictionaryItem("DocMDP");
        catalog << signatureReference;
        catalog.endDictionaryItem();
        catalog.endDictionary();
        catalog.endDictionaryItem();
        catalog.endDictionary();
        builder.mergeTo(builder.getCatalogReference(), catalog.takeObject());
    }

    /// A document of 2 pages A4 with /ID[0] (14.4), optionally with a viewport 1:100 on both pages and a certification
    static QString write(const QString& filePath, bool hasViewports, int certification)
    {
        pdf::PDFDocumentBuilder builder;
        for (int i = 0; i < 2; ++i)
        {
            const pdf::PDFObjectReference page = builder.appendPage(QRectF(0, 0, 595, 842));
            if (hasViewports)
            {
                pdf::PDFObjectFactory update;
                update.beginDictionary();
                update.beginDictionaryItem("VP");
                update << viewports(100.0 * 25.4 / 72.0, QStringLiteral("1 mm = 100 mm"));
                update.endDictionaryItem();
                update.endDictionary();
                builder.mergeTo(page, update.takeObject());
            }
        }
        if (certification > 0)
        {
            certify(builder, certification);
        }
        builder.ensureDocumentId();
        pdf::PDFDocument document = builder.build();
        return AppDocumentSamples::write(document, filePath) ? filePath : QString();
    }

    /// Metric 1:100 (1 mm = 100 mm)
    static PDFMeasureScale metric100()
    {
        return PDFMeasureScale(1.0, "mm", 100.0, "mm", QStringLiteral("Metric 1:100"));
    }

    /// The rows of the list: their titles and descriptions
    static QStringList rowTexts(const PDFAppToolGUIMeasure* gui)
    {
        QStringList texts;
        for (const pdf::PDFAppMeasureListModel::Row& row : gui->getListModel()->getRows())
        {
            texts << row.title + QStringLiteral(" | ") + row.description;
        }
        return texts;
    }

    /// The measurement annotations of the document
    static std::vector<pdf::PDFMeasureAnnotationInfo> annotations(pdf::PDFAppDocument* document)
    {
        const pdf::PDFDocumentPointer pdf = document->getDocument();
        std::vector<pdf::PDFInteger> pages(pdf->getCatalog()->getPageCount());
        std::iota(pages.begin(), pages.end(), pdf::PDFInteger(0));
        return pdf::PDFMeasureAnnotationInfo::readPages(pdf.data(), pages, 1000, 1000, nullptr, nullptr);
    }

    /// The canvas with the focus (Esc is the shortcut of the shell)
    static QWidget* focusCanvas(pdf::PDFAppDocumentTab* tab)
    {
        QWidget* canvas = AppToolShellFixture::canvasWidget(tab->getView());
        if (!canvas)
        {
            return nullptr;
        }
        canvas->window()->activateWindow();
        if (!QTest::qWaitForWindowActive(canvas->window()))
        {
            return nullptr;
        }
        canvas->setFocus();
        AppToolShellFixture::settle();
        return canvas;
    }

    /// A document of one page A4 with /Rotate \p rotate (Table 31)
    static QString writeRotated(const QString& filePath, int rotate)
    {
        pdf::PDFDocumentBuilder builder;
        const pdf::PDFObjectReference page = builder.appendPage(QRectF(0, 0, 595, 842));
        pdf::PDFObjectFactory update;
        update.beginDictionary();
        update.beginDictionaryItem("Rotate");
        update << pdf::PDFInteger(rotate);
        update.endDictionaryItem();
        update.endDictionary();
        builder.mergeTo(page, update.takeObject());
        pdf::PDFDocument document = builder.build();
        return AppDocumentSamples::write(document, filePath) ? filePath : QString();
    }
};

/// A shape drawn by the mouse on a page shown with a known number of pixels per point: the places of the clicks are
/// pixels of the canvas, so the expected values are computed from them by hand
class MeasureShapeDrawing
{
public:
    /// Opens a page A4 with /Rotate \p rotate, \p pixelsPerPoint pixels per point; lengths in inches, areas in square
    /// inches, real size (1:1)
    bool open(int rotate, qreal pixelsPerPoint, PDFAppMeasureDrawKind kind)
    {
        shell = MeasureGUITestHelper::open(fixture, MeasureGUITestHelper::writeRotated(fixture.path(QStringLiteral("Shape.pdf")), rotate), &tab);
        gui = MeasureGUITestHelper::gui(shell);
        overlay = gui ? gui->getOverlay() : nullptr;
        canvas = tab ? AppToolShellFixture::canvasWidget(tab->getView()) : nullptr;
        if (!overlay || !canvas)
        {
            return false;
        }
        shell->getModel()->setValue(QString::fromLatin1(pdf::PDFDocumentToolMeasure::PARAMETER_LENGTH_UNIT), QStringLiteral("in"));
        shell->getModel()->setValue(QString::fromLatin1(pdf::PDFDocumentToolMeasure::PARAMETER_AREA_UNIT), QStringLiteral("sqin"));
        gui->setDrawKind(kind);
        if (!zoom(pixelsPerPoint))
        {
            return false;
        }

        // The compiled page has come and with it the snap points of the page (the center is one of them, on a page with
        // /Rotate 90 too)
        const QPoint center = device(PAGE_CENTER);
        const bool isReady = AppToolShellFixture::waitFor([this, center]()
        {
            const pdf::PDFWidgetSnapshot snapshot = tab->getView()->getProxy()->getSnapshot();
            const pdf::PDFWidgetSnapshot::SnapshotItem* item = snapshot.getPageSnapshot(0);
            move(center);
            return item && item->compiledPage && overlay->getSnapMarks().size() == 1;
        });
        move(QPoint(1, 1));
        AppToolShellFixture::settle();
        return isReady;
    }

    /// The zoom of \p pixelsPerPoint pixels per point, the center of the page in the middle of the canvas
    bool zoom(qreal pixelsPerPoint)
    {
        pdf::PDFDrawWidgetProxy* proxy = tab->getView()->getProxy();
        proxy->zoom(proxy->getZoom() * pixelsPerPoint / scale());
        AppToolShellFixture::settle();
        proxy->scrollByPixels(canvas->rect().center() - device(PAGE_CENTER));
        AppToolShellFixture::settle();
        return qAbs(scale() / pixelsPerPoint - 1.0) < 0.0005;
    }

    QTransform matrix() const
    {
        const pdf::PDFWidgetSnapshot snapshot = tab->getView()->getProxy()->getSnapshot();
        const pdf::PDFWidgetSnapshot::SnapshotItem* item = snapshot.getPageSnapshot(0);
        return item ? item->pageToDeviceMatrix : QTransform();
    }

    qreal scale() const { return std::hypot(matrix().m11(), matrix().m12()); }
    QPoint device(const QPointF& pagePoint) const { return matrix().map(pagePoint).toPoint(); }

    void move(const QPoint& position)
    {
        QMouseEvent event(QEvent::MouseMove, position, canvas->mapToGlobal(position), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
        QCoreApplication::sendEvent(canvas, &event);
    }

    /// A move of the mouse to the place and a click there, as the user does it
    void click(const QPoint& position)
    {
        move(position);
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::NoModifier, position);
    }

    /// The first corner of the triangle of this many pixels: no snap point of the page (its corners, its center, the
    /// middles of its edges) is near to a corner of the triangle
    QPoint first() const { return canvas->rect().center() + QPoint(-90, -100); }
    QPoint second() const { return first() + QPoint(180, 0); }
    QPoint third() const { return first() + QPoint(180, 135); }

    /// The value of the triangle 180 x 135 x 225 pixels (a right angle, 3 : 4 : 5): the perimeter 540 px, the area
    /// 12150 px²; 72 points are an inch
    static QString triangleText(PDFAppMeasureDrawKind kind, qreal pixelsPerPoint)
    {
        return kind == PDFAppMeasureDrawKind::Perimeter ? QStringLiteral("p = %1 in").arg(540.0 / pixelsPerPoint / 72.0, 0, 'f', 2)
                                                        : QStringLiteral("A = %1 sq. in").arg(12150.0 / (pixelsPerPoint * pixelsPerPoint) / (72.0 * 72.0), 0, 'f', 2);
    }

    /// The titles of the list of the measurements
    QStringList values() const
    {
        QStringList texts;
        for (const pdf::PDFAppMeasureListModel::Row& row : gui->getListModel()->getRows())
        {
            texts << row.title;
        }
        return texts;
    }

    /// What the overlay draws over the canvas
    QImage drawn() const
    {
        QImage image(canvas->size(), QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        QPainter painter(&image);
        overlay->drawPostRendering(&painter, image.rect());
        return image;
    }

    static constexpr QPointF PAGE_CENTER = QPointF(297.5, 421.0);

    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* tab = nullptr;
    PDFDocumentToolShell* shell = nullptr;
    PDFAppToolGUIMeasure* gui = nullptr;
    pdf::PDFAppMeasureOverlay* overlay = nullptr;
    QWidget* canvas = nullptr;
};

using H = MeasureGUITestHelper;

class AppToolMeasureTest : public QObject
{
    Q_OBJECT

private slots:
    void registered();
    void startState();
    void leaderLines_data();
    void leaderLines();
    void drawingOnMorePages();
    void drawingByMouse();
    void saveAsAnnotationsOneUndoStep();
    void annotationsStorage();
    void lockedDocument();
    void documentWithoutBit6();
    void certifiedDocument();
    void calibration();
    void presets();
    void presetDescription();
    void scaleRememberedForDocument();
    void scaleFollowsRenamedDocument();
    void scaleFromDocument();
    void escapeOrder();
    void quitSaveAndCloseThenKeep();
    void listClickAfterSignal();
    void exportCsv();
    void framesInBothThemes();
    void figmaToolbarTitles();
    void figmaPanelTexts();
    void figmaEmptyStateAtTop();
    void figmaListTiles();
    void figmaMenuStatusTexts();
    void figmaExportKeepsSaveAsAnnotations();

    // The fix wave of step 7c (P2S7CFIXMEASURE)
    void fixAnnotationsReadInWorker();
    void fixPointsOnPage();
    void fixCalibrationOwnDialog();
    void fixCalibrationCanceled();
    void fixCanvasCallout();
    void fixSnapMarks();
    void fixLabelsBeside();
    void fixPanelFields();
    void scaleDialogFieldsNotCut();

    // Closing a shape by its first corner and by Enter (MC1, owner 2026-12-24)
    void closeBesideFirstPoint_data();
    void closeBesideFirstPoint();
    void closeBeforeOtherSnapPoints();
    void closeByEnter_data();
    void closeByEnter();
    void enterWithoutShapeToClose();
    void closeDegenerateShapes();
    void closeRingStates();
    void closeTexts();
    void projectionOfLastPoint();

    // Step A (PA2b): deferred deletion of the overlay and of the question
    void retireOverlayLeavesCanvasAtOnce();
    void retireToolClosesItsQuestion();

    // The review of the manual and the owner's words about it (2026-12-24)
    void outlineOfShapesIsClosed_data();
    void outlineOfShapesIsClosed();
    void clearAsksForMoreMeasurements();
    void settingsAreRemembered();
    void annotationRemovedByCross();
    void deleteKeyInTheList();
    void deleteKeyOnThePage();
    void deleteKeyOfTextField();
    void clickOnPageSelectsRow();
    void removalRefused();
    void removalAsksOwnerPassword();
    void onlySelectedMeasurementIsMarked();
    void calloutTitlesAreWhole();
    void scaleTilesAreWhole();

    // The dialog Keyboard shortcuts
    void listedKeys();
};

void AppToolMeasureTest::registered()
{
    // PDFAppBuiltinTools::registerAll (the context) registers the tool and its GUI once
    AppToolShellFixture fixture;
    QVERIFY(pdf::PDFDocumentToolRegistry::isImplemented(H::toolId()));
    QVERIFY(pdf::PDFDocumentToolGUIRegistry::getFactory(H::toolId()));
    const auto tool = pdf::PDFDocumentToolRegistry::getTool(H::toolId());
    PDFAppToolGUIMeasure::registerMeasureTools();
    QCOMPARE(pdf::PDFDocumentToolRegistry::getTool(H::toolId()), tool);
}

void AppToolMeasureTest::startState()
{
    // 471:5490: Save as Annotations Disabled without a measurement, the list "None yet" with its empty card, the
    // drawing mode Linear on, the default scale Real size (1:1); the units m, sq. m, ° (P7 choice of the frames);
    // the document has no /ID - its scale cannot be remembered (473:89712)
    AppToolShellFixture fixture;
    PDFDocumentToolShell* shell = H::openSimple(fixture);
    PDFAppToolGUIMeasure* gui = H::gui(shell);
    QVERIFY(gui);

    QCOMPARE(shell->getToolbar()->getConfirmText(), QStringLiteral("Save as Annotations"));
    QVERIFY(!shell->getToolbar()->getConfirmButton()->isEnabled());
    QCOMPARE(gui->getLeftHeader()->getTitleLabel()->text(), QStringLiteral("Measurements"));
    QCOMPARE(gui->getLeftHeader()->getSubtitleLabel()->text(), QStringLiteral("None yet"));
    QVERIFY(gui->getEmptyCard()->isVisible());

    QVERIFY(gui->isDrawing());
    QCOMPARE(gui->getDrawKind(), PDFAppMeasureDrawKind::Linear);
    QVERIFY(gui->getOverlay());
    QCOMPARE(gui->getOverlay()->getInput(), std::optional<PDFAppMeasureDrawKind>(PDFAppMeasureDrawKind::Linear));
    QCOMPARE(gui->getStatusTextWithoutEscape(), QStringLiteral("Linear: click the first point. Right-click starts over, C shows the large cross."));
    QVERIFY(gui->getStatusText().startsWith(gui->getStatusTextWithoutEscape() + QStringLiteral(" · ")));

    QCOMPARE(gui->getScaleSource(), PDFAppToolGUIMeasure::ScaleSource::Default);
    QCOMPARE(gui->getScale().getScaleFactor(), 1.0);
    QCOMPARE(gui->getScale().getName(), PDFMeasureScale::getDefaultPresets().front().getName());
    QCOMPARE(gui->getScaleSubtitleLabel()->text(), PDFMeasureScale::getDefaultPresets().front().getName() + QStringLiteral(" · the default scale"));

    const pdf::PDFMeasureDisplayUnits units = gui->getUnits();
    QCOMPARE(units.length, QByteArray("m"));
    QCOMPARE(units.area, QByteArray("sqm"));
    QCOMPARE(units.angle, QByteArray("deg"));

    QVERIFY(!gui->isDocumentIdentifiable());
    QCOMPARE(gui->getShownCallout(), std::optional<PDFAppToolGUIMeasure::Callout>(PDFAppToolGUIMeasure::Callout::NotRemembered));
    QVERIFY(gui->canWriteAnnotations());

    // The 8 kinds of the panel in 3 groups (471:6294), the toolbar buttons of 471:5490
    for (const PDFAppMeasureDrawKind kind : { PDFAppMeasureDrawKind::Horizontal, PDFAppMeasureDrawKind::Vertical, PDFAppMeasureDrawKind::Linear,
                                              PDFAppMeasureDrawKind::Perimeter, PDFAppMeasureDrawKind::RectanglePerimeter, PDFAppMeasureDrawKind::Area,
                                              PDFAppMeasureDrawKind::RectangleArea, PDFAppMeasureDrawKind::Angle })
    {
        QVERIFY(gui->getKindRow(kind));
    }
    QVERIFY(gui->getShowButton() && gui->getCrossButton() && gui->getClearButton() && gui->getExportButton());
    QVERIFY(!shell->getModel()->canUndo());
}

void AppToolMeasureTest::leaderLines_data()
{
    QTest::addColumn<int>("rotate");
    QTest::addColumn<int>("offset");
    QTest::addColumn<QString>("finish");
    for (const int rotate : { 0, 90 })
    {
        QTest::addRow("above rotate %d", rotate) << rotate << -60 << QStringLiteral("click");
        QTest::addRow("below rotate %d", rotate) << rotate << 45 << QStringLiteral("click");
        QTest::addRow("double click rotate %d", rotate) << rotate << 0 << QStringLiteral("doubleClick");
        QTest::addRow("enter rotate %d", rotate) << rotate << 0 << QStringLiteral("enter");
    }
}

void AppToolMeasureTest::leaderLines()
{
    // The third click puts the dimension line beside the measured points: /L and the value stay those of the
    // points, /LL is the distance, the appearance has the leader lines
    QFETCH(int, rotate);
    QFETCH(int, offset);
    QFETCH(QString, finish);

    H::keepsPlacement = true;
    const auto restore = qScopeGuard([]() { H::keepsPlacement = false; });
    MeasureShapeDrawing drawing;
    QVERIFY(drawing.open(rotate, 1.0, PDFAppMeasureDrawKind::Linear));
    drawing.shell->getModel()->setValue(QString::fromLatin1(pdf::PDFDocumentToolMeasure::PARAMETER_STORAGE), QString::fromLatin1(pdf::PDFDocumentToolMeasure::STORAGE_ANNOTATIONS));
    AppToolShellFixture::settle();
    pdf::PDFAppDocument* document = drawing.tab->getDocument();
    const int undoBefore = AppToolShellFixture::undoCount(document);

    // The first try is started again by the right button
    drawing.click(drawing.first());
    drawing.click(drawing.second());
    QVERIFY(drawing.overlay->isPlacing());
    QTest::mouseClick(drawing.canvas, Qt::RightButton, Qt::NoModifier, drawing.second());
    QVERIFY(!drawing.overlay->isPlacing() && drawing.overlay->getPoints().empty());

    drawing.click(drawing.first());
    drawing.click(drawing.second());
    QVERIFY(drawing.overlay->isPlacing());
    const std::vector<QPointF> points = drawing.overlay->getPoints();
    QVERIFY(H::annotations(document).empty());
    if (finish == QStringLiteral("click"))
    {
        drawing.click(drawing.first() + QPoint(70, offset));
    }
    else if (finish == QStringLiteral("doubleClick"))
    {
        QTest::mouseDClick(drawing.canvas, Qt::LeftButton, Qt::NoModifier, drawing.second());
    }
    else
    {
        drawing.canvas->setFocus();
        QTest::keyClick(drawing.canvas, Qt::Key_Return);
    }
    AppToolShellFixture::settle();
    QVERIFY(H::waitRead(drawing.gui));

    QCOMPARE(AppToolShellFixture::undoCount(document), undoBefore + 1);
    const std::vector<pdf::PDFMeasureAnnotationInfo> annotations = H::annotations(document);
    QCOMPARE(annotations.size(), size_t(1));
    QCOMPARE(annotations.front().text, QStringLiteral("2.50 in"));
    QCOMPARE(annotations.front().points.size(), size_t(2));
    for (size_t i = 0; i < 2; ++i)
    {
        QVERIFY(QLineF(annotations.front().points[i], points[i]).length() < 1e-3);
    }
    QVERIFY(qAbs(qAbs(annotations.front().leaderLine) - qAbs(offset)) < 0.6);

    // The side: the dimension line lies, where the click was
    const std::vector<QPointF> line = pdf::PDFMeasureGeometry::getDimensionLine(PDFMeasureKind::Distance, annotations.front().points, annotations.front().leaderLine);
    QVERIFY(QLineF(drawing.matrix().map(line.front()), QPointF(drawing.first() + QPoint(0, offset))).length() < 2.0);

    const pdf::PDFDocumentPointer pdf = document->getDocument();
    const pdf::PDFDictionary* dictionary = pdf->getDictionaryFromObject(pdf->getObjectByReference(annotations.front().annotation));
    QVERIFY(dictionary);
    QCOMPARE(dictionary->hasKey("LL"), offset != 0);
    pdf::PDFDocumentDataLoaderDecorator loader(pdf.data());
    const QRectF rectangle = loader.readRectangle(dictionary->get("Rect"), QRectF());
    for (const QPointF& point : line)
    {
        QVERIFY(rectangle.adjusted(-0.1, -0.1, 0.1, 0.1).contains(point));
    }
}

void AppToolMeasureTest::drawingOnMorePages()
{
    // FM-9 cancelled: measurements may lie on different pages, each one on the page of its first point; the
    // values by the scale of now (471:7608), the horizontal kind measures the horizontal part only
    AppToolShellFixture fixture;
    PDFDocumentToolShell* shell = H::openSimple(fixture);
    PDFAppToolGUIMeasure* gui = H::gui(shell);
    QVERIFY(gui);
    pdf::PDFAppMeasureOverlay* overlay = gui->getOverlay();
    QVERIFY(overlay);
    gui->setScale(H::metric100());
    AppToolShellFixture::settle();

    // The document cannot be identified: the scale is used, but not remembered (473:89712)
    QCOMPARE(gui->getScaleSource(), PDFAppToolGUIMeasure::ScaleSource::Session);
    QCOMPARE(gui->getScaleSubtitleLabel()->text(), QStringLiteral("Metric 1:100 · not remembered"));

    // Linear on page 1: 72 pt = 25.4 mm on the paper = 2.54 m
    overlay->addPoint(0, QPointF(100, 100));
    QCOMPARE(overlay->getPoints().size(), size_t(1));
    QVERIFY(gui->getStatusTextWithoutEscape().startsWith(QStringLiteral("Linear: click the second point.")));
    overlay->addPoint(0, QPointF(172, 100));
    AppToolShellFixture::settle();
    QCOMPARE(gui->getMeasurements().size(), size_t(1));

    // Horizontal on page 2 (300 × 400 pt): the second point has the height of the first one
    gui->setDrawKind(PDFAppMeasureDrawKind::Horizontal);
    AppToolShellFixture::settle();
    overlay->addPoint(1, QPointF(200, 300));
    overlay->addPoint(1, QPointF(272, 380));
    AppToolShellFixture::settle();
    QCOMPARE(gui->getMeasurements().size(), size_t(2));
    QCOMPARE(gui->getMeasurements()[1].pageIndex, pdf::PDFInteger(1));
    QCOMPARE(gui->getMeasurements()[1].points, std::vector<QPointF>({ QPointF(200, 300), QPointF(272, 300) }));
    QCOMPARE(gui->getMeasurements()[1].drawKind, PDFAppMeasureDrawKind::Horizontal);

    QCOMPARE(H::rowTexts(gui), QStringList({ QStringLiteral("2.54 m | Length · page 1 · 1:100"), QStringLiteral("2.54 m | Length · page 2 · 1:100") }));
    QCOMPARE(gui->getLeftHeader()->getSubtitleLabel()->text(), QStringLiteral("2 temporary"));
    QVERIFY(!gui->getEmptyCard()->isVisible());
    QVERIFY(gui->getListModel()->index(0).data(pdf::PDFComponentRoles::TagRole).toString().isEmpty());
    QVERIFY(shell->getToolbar()->getConfirmButton()->isEnabled());

    // A temporary measurement uses the scale of now (471:7608)
    gui->setScale(PDFMeasureScale(1.0, "mm", 50.0, "mm", QStringLiteral("Metric 1:50")));
    AppToolShellFixture::settle();
    QCOMPARE(H::rowTexts(gui), QStringList({ QStringLiteral("1.27 m | Length · page 1 · 1:50"), QStringLiteral("1.27 m | Length · page 2 · 1:50") }));

    // The × of a row removes the temporary measurement; Clear removes the rest
    QVERIFY(gui->removeMeasurement(gui->getMeasurements()[0].id));
    QCOMPARE(gui->getMeasurements().size(), size_t(1));
    gui->getClearButton()->click();
    AppToolShellFixture::settle();
    QVERIFY(gui->getMeasurements().empty());
    QVERIFY(!shell->getToolbar()->getConfirmButton()->isEnabled());
    QCOMPARE(gui->getLeftHeader()->getSubtitleLabel()->text(), QStringLiteral("None yet"));
}

void AppToolMeasureTest::drawingByMouse()
{
    // The clicks on the canvas pick the points; the right button starts the drawing over (471:5490)
    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* tab = nullptr;
    PDFDocumentToolShell* shell = H::openSimple(fixture, &tab);
    PDFAppToolGUIMeasure* gui = H::gui(shell);
    QVERIFY(gui);
    pdf::PDFAppMeasureOverlay* overlay = gui->getOverlay();
    QVERIFY(overlay);

    QVERIFY(AppToolShellFixture::clickPage(tab->getView(), 0, QPointF(200, 300)));
    AppToolShellFixture::settle();
    QCOMPARE(overlay->getPoints().size(), size_t(1));
    QCOMPARE(overlay->getPage(), pdf::PDFInteger(0));
    QVERIFY(AppToolShellFixture::clickPage(tab->getView(), 0, QPointF(250, 300), Qt::NoModifier, Qt::RightButton));
    AppToolShellFixture::settle();
    QVERIFY(overlay->getPoints().empty());
    QVERIFY(gui->getMeasurements().empty());

    QVERIFY(AppToolShellFixture::clickPage(tab->getView(), 0, QPointF(200, 300)));
    QVERIFY(AppToolShellFixture::clickPage(tab->getView(), 0, QPointF(300, 300)));
    AppToolShellFixture::settle();
    QCOMPARE(gui->getMeasurements().size(), size_t(1));
    QCOMPARE(gui->getMeasurements()[0].pageIndex, pdf::PDFInteger(0));
    QCOMPARE(gui->getMeasurements()[0].kind, PDFMeasureKind::Distance);
    QVERIFY(overlay->getPoints().empty());

    // The big cross (C) follows the button
    QVERIFY(!overlay->isCrossShown());
    gui->getCrossButton()->click();
    QVERIFY(overlay->isCrossShown());

    // Show hides the measurements on the canvas, the list stays
    gui->getShowButton()->click();
    QVERIFY(!overlay->isShown());
    QCOMPARE(gui->getListModel()->rowCount(), 1);
}

void AppToolMeasureTest::saveAsAnnotationsOneUndoStep()
{
    // Save as Annotations (473:90043): the temporary measurements of both pages become measurement annotations
    // (Table 178 /IT, 12.9 /Measure) in one step of Undo; the rows get the tag Annotation; Undo takes them back
    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* tab = nullptr;
    PDFDocumentToolShell* shell = H::openSimple(fixture, &tab);
    PDFAppToolGUIMeasure* gui = H::gui(shell);
    QVERIFY(gui);
    pdf::PDFAppDocument* document = tab->getDocument();
    gui->setScale(H::metric100());
    QVERIFY(gui->addMeasurement(0, PDFMeasureKind::Distance, { QPointF(100, 100), QPointF(172, 100) }, PDFAppMeasureDrawKind::Linear));
    QVERIFY(gui->addMeasurement(1, PDFMeasureKind::Area, { QPointF(100, 100), QPointF(172, 100), QPointF(172, 172), QPointF(100, 172) }, PDFAppMeasureDrawKind::Area));
    AppToolShellFixture::settle();
    const int undoBefore = AppToolShellFixture::undoCount(document);

    QTest::mouseClick(shell->getToolbar()->getConfirmButton(), Qt::LeftButton);
    AppToolShellFixture::settle();
    QVERIFY(H::waitRead(gui));
    QCOMPARE(AppToolShellFixture::undoCount(document), undoBefore + 1);
    QVERIFY(gui->getMeasurements().empty());
    QVERIFY(shell->getState() == PDFDocumentToolShell::State::Editing);

    const std::vector<pdf::PDFMeasureAnnotationInfo> annotations = H::annotations(document);
    QCOMPARE(annotations.size(), size_t(2));
    QCOMPARE(annotations[0].pageIndex, pdf::PDFInteger(0));
    QCOMPARE(annotations[0].kind, PDFMeasureKind::Distance);
    QVERIFY(annotations[0].hasMeasure);
    QVERIFY(qAbs(annotations[0].value - 2.54) < 1e-6);
    QCOMPARE(annotations[0].text, QStringLiteral("2.54 m"));
    QCOMPARE(annotations[1].pageIndex, pdf::PDFInteger(1));
    QCOMPARE(annotations[1].kind, PDFMeasureKind::Area);
    QVERIFY(qAbs(annotations[1].value - 2.54 * 2.54) < 1e-6);

    // The annotation of page 1 is a Line of the intent LineDimension (Table 178), the one of page 2 a Polygon
    // of PolygonDimension (Table 181)
    const pdf::PDFDocumentPointer pdf = document->getDocument();
    const pdf::PDFDictionary* line = pdf->getDictionaryFromObject(pdf->getObjectByReference(annotations[0].annotation));
    QVERIFY(line);
    QCOMPARE(pdf->getObject(line->get("Subtype")).getString(), QByteArray("Line"));
    QCOMPARE(pdf->getObject(line->get("IT")).getString(), QByteArray("LineDimension"));
    const pdf::PDFDictionary* polygon = pdf->getDictionaryFromObject(pdf->getObjectByReference(annotations[1].annotation));
    QVERIFY(polygon);
    QCOMPARE(pdf->getObject(polygon->get("Subtype")).getString(), QByteArray("Polygon"));
    QCOMPARE(pdf->getObject(polygon->get("IT")).getString(), QByteArray("PolygonDimension"));

    QCOMPARE(gui->getListModel()->rowCount(), 2);
    QCOMPARE(gui->getListModel()->index(0).data(pdf::PDFComponentRoles::TagRole).toString(), QStringLiteral("Annotation"));
    QCOMPARE(gui->getListModel()->index(1).data(pdf::PDFComponentRoles::TagRole).toString(), QStringLiteral("Annotation"));
    QCOMPARE(gui->getLeftHeader()->getSubtitleLabel()->text(), QStringLiteral("0 temporary · 2 stored as annotations"));
    QCOMPARE(gui->getNotice(), PDFAppToolGUIMeasure::Notice::Converted);
    QCOMPARE(gui->getShownCallout(), std::optional<PDFAppToolGUIMeasure::Callout>(PDFAppToolGUIMeasure::Callout::Converted));
    QCOMPARE(gui->getStatusTextWithoutEscape(), QStringLiteral("2 measurements were stored in the document as annotations."));
    QCOMPARE(gui->getCallout(PDFAppToolGUIMeasure::Callout::Converted)->getTitleLabel()->text(), QStringLiteral("2 measurements saved as annotations"));
    QVERIFY(!shell->getToolbar()->getConfirmButton()->isEnabled());

    // Undo of the tool: both annotations go in one step (FM-10)
    shell->getUndoTarget()->undo();
    AppToolShellFixture::settle();
    QVERIFY(H::waitRead(gui));
    QVERIFY(H::annotations(document).empty());
    QCOMPARE(AppToolShellFixture::undoCount(document), undoBefore);
    QCOMPARE(gui->getListModel()->rowCount(), 0);
}

void AppToolMeasureTest::annotationsStorage()
{
    // 471:7947: Annotations in the document writes every measurement at once, one step of Undo each
    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* tab = nullptr;
    PDFDocumentToolShell* shell = H::openSimple(fixture, &tab);
    PDFAppToolGUIMeasure* gui = H::gui(shell);
    QVERIFY(gui);
    pdf::PDFAppDocument* document = tab->getDocument();
    shell->getModel()->setValue(QString::fromLatin1(pdf::PDFDocumentToolMeasure::PARAMETER_STORAGE), QString::fromLatin1(pdf::PDFDocumentToolMeasure::STORAGE_ANNOTATIONS));
    AppToolShellFixture::settle();

    // The callout of 471:7947 replaces the one of 473:89712 (the first one of the order, which applies, is the
    // not remembered scale - the scale is not remembered by an unidentified document)
    QCOMPARE(gui->getShownCallout(), std::optional<PDFAppToolGUIMeasure::Callout>(PDFAppToolGUIMeasure::Callout::NotRemembered));
    shell->getModel()->setValue(QString::fromLatin1(pdf::PDFDocumentToolMeasure::PARAMETER_REMEMBER_SCALE), false);
    AppToolShellFixture::settle();
    QCOMPARE(gui->getShownCallout(), std::optional<PDFAppToolGUIMeasure::Callout>(PDFAppToolGUIMeasure::Callout::Annotations));

    const int undoBefore = AppToolShellFixture::undoCount(document);
    QVERIFY(gui->addMeasurement(1, PDFMeasureKind::Angle, { QPointF(172, 100), QPointF(100, 100), QPointF(100, 172) }, PDFAppMeasureDrawKind::Angle));
    AppToolShellFixture::settle();
    QVERIFY(H::waitRead(gui));
    QCOMPARE(AppToolShellFixture::undoCount(document), undoBefore + 1);
    QVERIFY(gui->getMeasurements().empty());
    QCOMPARE(gui->getAnnotations().size(), size_t(1));
    QCOMPARE(gui->getAnnotations()[0].kind, PDFMeasureKind::Angle);
    QCOMPARE(gui->getAnnotations()[0].pageIndex, pdf::PDFInteger(1));
    QCOMPARE(gui->getAnnotations()[0].text, QStringLiteral("90.00 °"));
    QVERIFY(gui->addMeasurement(0, PDFMeasureKind::Distance, { QPointF(100, 100), QPointF(172, 100) }, PDFAppMeasureDrawKind::Linear));
    AppToolShellFixture::settle();
    QVERIFY(H::waitRead(gui));
    QCOMPARE(AppToolShellFixture::undoCount(document), undoBefore + 2);
    QCOMPARE(H::annotations(document).size(), size_t(2));

    // The rows by their pages: page 1 first
    QCOMPARE(gui->getListModel()->getRows()[0].pageIndex, pdf::PDFInteger(0));
    QCOMPARE(gui->getListModel()->getRows()[1].pageIndex, pdf::PDFInteger(1));

    // A selected annotation is highlighted on the canvas (FM-28)
    gui->selectRow(1);
    AppToolShellFixture::settle();
    QCOMPARE(gui->getSelectedRow(), 1);
    QCOMPARE(gui->getOverlay()->getShapes().size(), size_t(1));
    QVERIFY(gui->getOverlay()->getShapes()[0].isSelected);
    QVERIFY(gui->getOverlay()->getShapes()[0].isAnnotation);
    QCOMPARE(gui->getOverlay()->getShapes()[0].pageIndex, pdf::PDFInteger(1));

    shell->getUndoTarget()->undo();
    AppToolShellFixture::settle();
    QVERIFY(H::waitRead(gui));
    QCOMPARE(H::annotations(document).size(), size_t(1));
    QCOMPARE(gui->getAnnotations().size(), size_t(1));
}

void AppToolMeasureTest::lockedDocument()
{
    // FM-1, FM-3: a locked document keeps the temporary measurements and the CSV; Save as Annotations is
    // Disabled, the storage Annotations keeps them temporary
    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* tab = nullptr;
    PDFDocumentToolShell* shell = H::openSimple(fixture, &tab);
    PDFAppToolGUIMeasure* gui = H::gui(shell);
    QVERIFY(gui);
    pdf::PDFAppDocument* document = tab->getDocument();
    QVERIFY(gui->addMeasurement(0, PDFMeasureKind::Distance, { QPointF(100, 100), QPointF(172, 100) }, PDFAppMeasureDrawKind::Linear));
    AppToolShellFixture::settle();
    QVERIFY(shell->getToolbar()->getConfirmButton()->isEnabled());

    document->setLocked(true);
    AppToolShellFixture::settle();
    QCOMPARE(gui->getShownCallout(), std::optional<PDFAppToolGUIMeasure::Callout>(PDFAppToolGUIMeasure::Callout::Refusal));
    QCOMPARE(gui->getCallout(PDFAppToolGUIMeasure::Callout::Refusal)->getTitleLabel()->text(), QStringLiteral("Document is locked"));
    QVERIFY(!gui->canWriteAnnotations());
    QVERIFY(!shell->getToolbar()->getConfirmButton()->isEnabled());

    const int undoBefore = AppToolShellFixture::undoCount(document);
    shell->getModel()->setValue(QString::fromLatin1(pdf::PDFDocumentToolMeasure::PARAMETER_STORAGE), QString::fromLatin1(pdf::PDFDocumentToolMeasure::STORAGE_ANNOTATIONS));
    QVERIFY(gui->addMeasurement(0, PDFMeasureKind::Distance, { QPointF(100, 200), QPointF(172, 200) }, PDFAppMeasureDrawKind::Linear));
    QVERIFY(!gui->saveAsAnnotations());
    AppToolShellFixture::settle();
    QCOMPARE(gui->getMeasurements().size(), size_t(2));
    QCOMPARE(AppToolShellFixture::undoCount(document), undoBefore);
    QVERIFY(H::annotations(document).empty());

    // Unlocked: the measurements can be saved again
    document->setLocked(false);
    AppToolShellFixture::settle();
    QVERIFY(gui->canWriteAnnotations());
    QVERIFY(shell->getToolbar()->getConfirmButton()->isEnabled());
}

void AppToolMeasureTest::documentWithoutBit6()
{
    // 473:90704, FM-2: without bit 6 of Table 22 no annotation is written; the owner password is offered
    // (Enter Owner Password…), the measurements stay temporary
    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* tab = nullptr;
    PDFDocumentToolShell* shell = H::open(fixture, AppDocumentSamples::restricted(fixture.folder()), &tab);
    PDFAppToolGUIMeasure* gui = H::gui(shell);
    QVERIFY(gui);
    pdf::PDFAppDocument* document = tab->getDocument();

    QCOMPARE(gui->getShownCallout(), std::optional<PDFAppToolGUIMeasure::Callout>(PDFAppToolGUIMeasure::Callout::Refusal));
    QCOMPARE(gui->getCallout(PDFAppToolGUIMeasure::Callout::Refusal)->getTitleLabel()->text(), QStringLiteral("This document does not allow new annotations."));
    QVERIFY(gui->getOwnerPasswordLink()->isVisible());
    QVERIFY(!gui->canWriteAnnotations());

    const int undoBefore = AppToolShellFixture::undoCount(document);
    QVERIFY(gui->addMeasurement(0, PDFMeasureKind::Distance, { QPointF(300, 400), QPointF(372, 400) }, PDFAppMeasureDrawKind::Linear));
    AppToolShellFixture::settle();
    QCOMPARE(gui->getMeasurements().size(), size_t(1));
    QVERIFY(!shell->getToolbar()->getConfirmButton()->isEnabled());

    // The measurement of another producer (the rectangle "square" is no measurement) is not listed; the CSV has
    // the temporary one
    QCOMPARE(gui->getAnnotations().size(), size_t(0));
    QCOMPARE(gui->createData().value(QString::fromLatin1(pdf::PDFDocumentToolMeasure::DATA_MEASUREMENTS)).toArray().size(), 1);
    QCOMPARE(AppToolShellFixture::undoCount(document), undoBefore);
}

void AppToolMeasureTest::certifiedDocument()
{
    // 12.8.2.2, Table 257: a certification of P = 1 allows no new annotation (P = 3 does)
    AppToolShellFixture fixture;
    PDFDocumentToolShell* shell = H::open(fixture, H::write(fixture.path(QStringLiteral("Certified.pdf")), false, 1));
    PDFAppToolGUIMeasure* gui = H::gui(shell);
    QVERIFY(gui);
    QCOMPARE(gui->getShownCallout(), std::optional<PDFAppToolGUIMeasure::Callout>(PDFAppToolGUIMeasure::Callout::Refusal));
    QCOMPARE(gui->getCallout(PDFAppToolGUIMeasure::Callout::Refusal)->getTitleLabel()->text(), QStringLiteral("The certification of this document does not allow new annotations."));
    QVERIFY(!gui->getOwnerPasswordLink()->isVisible());
    QVERIFY(gui->addMeasurement(0, PDFMeasureKind::Distance, { QPointF(300, 400), QPointF(372, 400) }, PDFAppMeasureDrawKind::Linear));
    QVERIFY(!gui->saveAsAnnotations());

    AppToolShellFixture fixtureP3;
    PDFDocumentToolShell* shellP3 = H::open(fixtureP3, H::write(fixtureP3.path(QStringLiteral("CertifiedP3.pdf")), false, 3));
    PDFAppToolGUIMeasure* guiP3 = H::gui(shellP3);
    QVERIFY(guiP3);
    QVERIFY(guiP3->canWriteAnnotations());
}

void AppToolMeasureTest::calibration()
{
    // 471:7363, 473:6438: Calibrate Scale… - two points of a known distance, the real distance gives the scale;
    // 473:6755: a zero length cannot give a scale (Cancel | Pick Again)
    AppToolShellFixture fixture;
    PDFDocumentToolShell* shell = H::openSimple(fixture);
    PDFAppToolGUIMeasure* gui = H::gui(shell);
    QVERIFY(gui);
    pdf::PDFAppMeasureOverlay* overlay = gui->getOverlay();
    QVERIFY(overlay);
    pdf::PDFMeasureScaleRepository repository(fixture.context->getDatabase());
    const size_t presetCount = repository.getPresets().size();

    gui->startCalibration();
    QVERIFY(gui->isCalibrating());
    QCOMPARE(overlay->getInput(), std::optional<PDFAppMeasureDrawKind>(PDFAppMeasureDrawKind::Calibrate));
    QCOMPARE(gui->getStatusTextWithoutEscape(), QStringLiteral("Calibrate: click the first point of a known distance. Right-click starts over."));
    QCOMPARE(gui->getEscapeModeName(), QStringLiteral("Calibrate"));

    // 72 pt on the paper = 25.4 mm; the real distance 2.54 m gives 1:100
    overlay->addPoint(0, QPointF(100, 100));
    overlay->addPoint(0, QPointF(100, 172));
    QVERIFY(AppToolShellFixture::waitFor([gui]() { return gui->getCalibrationDialog() != nullptr; }));
    pdf::PDFAppMeasureScaleDialog* dialog = gui->getCalibrationDialog();
    QCOMPARE(dialog->getMode(), pdf::PDFAppMeasureScaleDialog::Mode::Calibrate);
    QCOMPARE(dialog->getPaperValueBox()->value(), 25.4);
    QCOMPARE(dialog->getPaperUnitBox()->currentData().toString(), QStringLiteral("mm"));
    dialog->getRealUnitBox()->setCurrentIndex(dialog->getRealUnitBox()->findData(QStringLiteral("m")));
    dialog->getRealValueBox()->setValue(2.54);
    QCOMPARE(dialog->getResultLabel()->text(), QStringLiteral("1 : 100"));
    QVERIFY(dialog->getAcceptButton()->isEnabled());
    dialog->getAcceptButton()->click();
    AppToolShellFixture::settle();
    QVERIFY(!gui->getCalibrationDialog());
    QVERIFY(!gui->isCalibrating());
    QVERIFY(qAbs(gui->getScale().getScaleFactor() - 100.0) < 1e-9);
    QCOMPARE(gui->getScaleSource(), PDFAppToolGUIMeasure::ScaleSource::Session);

    // No name: no new preset
    QCOMPARE(repository.getPresets().size(), presetCount);

    // A calibration with a name is saved as a preset too
    gui->startCalibration();
    overlay->addPoint(0, QPointF(100, 100));
    overlay->addPoint(0, QPointF(172, 100));
    QVERIFY(AppToolShellFixture::waitFor([gui]() { return gui->getCalibrationDialog() != nullptr; }));
    dialog = gui->getCalibrationDialog();
    dialog->getRealUnitBox()->setCurrentIndex(dialog->getRealUnitBox()->findData(QStringLiteral("mm")));
    dialog->getRealValueBox()->setValue(254.0);
    dialog->getNameEdit()->setText(QStringLiteral("Detail 1:10"));
    dialog->getAcceptButton()->click();
    AppToolShellFixture::settle();
    QVERIFY(qAbs(gui->getScale().getScaleFactor() - 10.0) < 1e-9);
    QCOMPARE(repository.getPresets().size(), presetCount + 1);
    QCOMPARE(repository.getPresets().back().getName(), QStringLiteral("Detail 1:10"));

    // 473:6755: the zero length - Pick Again starts the calibration again
    Q_EMIT overlay->calibrationPicked(0, 0.0);
    AppToolShellFixture::settle();
    QPointer<pdf::PDFMessageBox> zeroLength = gui->getZeroLengthDialog();
    QVERIFY(zeroLength && zeroLength->isVisible());
    QVERIFY(!gui->isCalibrating());
    QPushButton* again = zeroLength->findChild<QPushButton*>(QStringLiteral("measureZeroLengthAgain"));
    QVERIFY(again);
    QCOMPARE(again->text(), QStringLiteral("Pick Again"));
    again->click();
    AppToolShellFixture::settle();
    QVERIFY(!zeroLength);
    QVERIFY(gui->isCalibrating());
    QVERIFY(qAbs(gui->getScale().getScaleFactor() - 10.0) < 1e-9);
}

void AppToolMeasureTest::presets()
{
    // 473:7412, 473:7860: Manage Presets… - a new preset needs its name; the presets live in the database
    // (migration 4) and the panel Scale offers them (471:6943)
    AppToolShellFixture fixture;
    PDFDocumentToolShell* shell = H::openSimple(fixture);
    PDFAppToolGUIMeasure* gui = H::gui(shell);
    QVERIFY(gui);
    pdf::PDFMeasureScaleRepository repository(fixture.context->getDatabase());
    QCOMPARE(repository.getPresets().size(), PDFMeasureScale::getDefaultPresets().size());

    QPointer<pdf::PDFAppMeasurePresetsDialog> dialog = gui->openPresetsDialog();
    QVERIFY(dialog);
    QCOMPARE(dialog->getPresets().size(), PDFMeasureScale::getDefaultPresets().size());
    QPointer<pdf::PDFAppMeasureScaleDialog> add = dialog->addPreset();
    QVERIFY(add);
    QCOMPARE(add->getMode(), pdf::PDFAppMeasureScaleDialog::Mode::AddPreset);
    add->getPaperUnitBox()->setCurrentIndex(add->getPaperUnitBox()->findData(QStringLiteral("mm")));
    add->getRealUnitBox()->setCurrentIndex(add->getRealUnitBox()->findData(QStringLiteral("mm")));
    add->getPaperValueBox()->setValue(1.0);
    add->getRealValueBox()->setValue(250.0);
    QCOMPARE(add->getResultLabel()->text(), QStringLiteral("1 : 250"));
    QVERIFY(!add->getAcceptButton()->isEnabled());
    add->getNameEdit()->setText(QStringLiteral("Site 1:250"));
    QVERIFY(add->getAcceptButton()->isEnabled());
    add->getAcceptButton()->click();
    AppToolShellFixture::settle();
    QVERIFY(!add);
    QCOMPARE(dialog->getPresets().size(), PDFMeasureScale::getDefaultPresets().size() + 1);

    // Nothing is stored before Save Presets
    QCOMPARE(repository.getPresets().size(), PDFMeasureScale::getDefaultPresets().size());
    dialog->getSaveButton()->click();
    AppToolShellFixture::settle();
    QVERIFY(!dialog);
    const std::vector<PDFMeasureScale> stored = repository.getPresets();
    QCOMPARE(stored.size(), PDFMeasureScale::getDefaultPresets().size() + 1);
    QCOMPARE(stored.back().getName(), QStringLiteral("Site 1:250"));
    QVERIFY(qAbs(stored.back().getScaleFactor() - 250.0) < 1e-9);

    // The panel Scale offers the new preset
    bool isOffered = false;
    for (const pdf::PDFTileRow* row : gui->getScalePanel()->findChildren<pdf::PDFTileRow*>())
    {
        isOffered = isOffered || row->getTitle() == QStringLiteral("Site 1:250");
    }
    QVERIFY(isOffered);

    // Restore Defaults asks first; the default presets come back after Save Presets
    dialog = gui->openPresetsDialog();
    QVERIFY(dialog);
    QPointer<pdf::PDFMessageBox> question = dialog->restoreDefaults();
    QVERIFY(question);
    QVERIFY(question->isVisible());
    QPushButton* restore = nullptr;
    for (QPushButton* button : question->findChildren<QPushButton*>())
    {
        restore = button->text() == QStringLiteral("Restore Defaults") ? button : restore;
    }
    QVERIFY(restore);
    restore->click();
    AppToolShellFixture::settle();
    QVERIFY(dialog->isRestored());
    dialog->getSaveButton()->click();
    AppToolShellFixture::settle();
    QCOMPARE(repository.getPresets().size(), PDFMeasureScale::getDefaultPresets().size());
    QVERIFY(!repository.arePresetsEdited());
}

void AppToolMeasureTest::presetDescription()
{
    // 473:92070, 473:7024, 473:7412, 473:7860: the dialogs of a scale have the field Description (empty for a new
    // scale); a preset and the default scale keep it in the database, the column Description of Manage Presets shows it
    AppToolShellFixture fixture;
    PDFDocumentToolShell* shell = H::openSimple(fixture);
    PDFAppToolGUIMeasure* gui = H::gui(shell);
    QVERIFY(gui);
    pdf::PDFMeasureScaleRepository repository(fixture.context->getDatabase());

    // 473:92070: the default scale "Real size (1:1)" with "The drawing is in the real size"; a new default keeps the
    // description of its field
    QPointer<pdf::PDFAppMeasureScaleDialog> defaultDialog = gui->openDefaultScaleDialog();
    QVERIFY(defaultDialog);
    QCOMPARE(defaultDialog->getNameEdit()->text(), QStringLiteral("Real size (1:1)"));
    QCOMPARE(defaultDialog->getDescriptionEdit()->text(), QStringLiteral("The drawing is in the real size"));
    defaultDialog->getRealValueBox()->setValue(100.0);
    defaultDialog->getNameEdit()->setText(QStringLiteral("Metric 1:100"));
    defaultDialog->getDescriptionEdit()->setText(QStringLiteral("Site plans"));
    defaultDialog->getAcceptButton()->click();
    AppToolShellFixture::settle();
    QVERIFY(!defaultDialog);
    QCOMPARE(repository.getDefaultScale().getDescription(), QStringLiteral("Site plans"));
    defaultDialog = gui->openDefaultScaleDialog();
    QVERIFY(defaultDialog);
    QCOMPARE(defaultDialog->getDescriptionEdit()->text(), QStringLiteral("Site plans"));
    defaultDialog->reject();
    AppToolShellFixture::settle();

    // 473:7024: a new scale starts without a description; a named custom scale becomes a preset with its description
    QPointer<pdf::PDFAppMeasureScaleDialog> custom = gui->openCustomScaleDialog();
    QVERIFY(custom);
    QVERIFY(custom->getDescriptionEdit()->text().isEmpty());
    custom->getPaperUnitBox()->setCurrentIndex(custom->getPaperUnitBox()->findData(QStringLiteral("mm")));
    custom->getRealUnitBox()->setCurrentIndex(custom->getRealUnitBox()->findData(QStringLiteral("mm")));
    custom->getPaperValueBox()->setValue(1.0);
    custom->getRealValueBox()->setValue(75.0);
    custom->getNameEdit()->setText(QStringLiteral("Metric 1:75"));
    custom->getDescriptionEdit()->setText(QStringLiteral("  Facade details  "));
    custom->getAcceptButton()->click();
    AppToolShellFixture::settle();
    QVERIFY(!custom);
    QCOMPARE(repository.getPresets().back().getName(), QStringLiteral("Metric 1:75"));
    QCOMPARE(repository.getPresets().back().getDescription(), QStringLiteral("Facade details"));

    // 473:7412: the column Description; Edit… shows the description of the preset and changes it; Add Preset
    // (473:7860) starts empty
    QPointer<pdf::PDFAppMeasurePresetsDialog> dialog = gui->openPresetsDialog();
    QVERIFY(dialog);
    const int last = int(dialog->getPresets().size()) - 1;
    QAbstractItemModel* model = dialog->getTable()->model();
    QCOMPARE(model->headerData(2, Qt::Horizontal).toString(), QStringLiteral("Description"));
    QCOMPARE(model->index(last, 2).data().toString(), QStringLiteral("Facade details"));
    QCOMPARE(model->index(0, 2).data().toString(), QStringLiteral("The drawing is in the real size"));
    dialog->selectPreset(last);
    QPointer<pdf::PDFAppMeasureScaleDialog> edit = dialog->editPreset();
    QVERIFY(edit);
    QCOMPARE(edit->getDescriptionEdit()->text(), QStringLiteral("Facade details"));
    edit->getDescriptionEdit()->setText(QStringLiteral("Elevations"));
    edit->getAcceptButton()->click();
    AppToolShellFixture::settle();
    QVERIFY(!edit);
    QCOMPARE(dialog->getPresets().back().getDescription(), QStringLiteral("Elevations"));
    QCOMPARE(model->index(last, 2).data().toString(), QStringLiteral("Elevations"));
    QPointer<pdf::PDFAppMeasureScaleDialog> add = dialog->addPreset();
    QVERIFY(add);
    QVERIFY(add->getDescriptionEdit()->text().isEmpty());
    add->reject();
    AppToolShellFixture::settle();
    dialog->getSaveButton()->click();
    AppToolShellFixture::settle();
    QVERIFY(!dialog);
    QCOMPARE(repository.getPresets().back().getDescription(), QStringLiteral("Elevations"));
    QCOMPARE(repository.getPresets().front().getDescription(), QStringLiteral("The drawing is in the real size"));
}

void AppToolMeasureTest::scaleRememberedForDocument()
{
    // 473:9500, Q7.4: a scale chosen for a document with a file and /ID[0] is remembered by the application (never
    // written into the document) and used the next time; Remember off keeps it for the session only
    AppToolShellFixture fixture;
    const QString filePath = H::write(fixture.path(QStringLiteral("Identified.pdf")), false, 0);
    pdf::PDFAppDocumentTab* tab = nullptr;
    QPointer<PDFDocumentToolShell> shell = H::open(fixture, filePath, &tab);
    PDFAppToolGUIMeasure* gui = H::gui(shell);
    QVERIFY(gui);
    QVERIFY(gui->isDocumentIdentifiable());
    QCOMPARE(gui->getShownCallout(), std::nullopt);
    const quint64 versionBefore = tab->getDocument()->getVersion();

    gui->setScale(H::metric100());
    AppToolShellFixture::settle();
    QCOMPARE(gui->getScaleSource(), PDFAppToolGUIMeasure::ScaleSource::Remembered);
    QCOMPARE(gui->getScaleSubtitleLabel()->text(), QStringLiteral("Metric 1:100 · remembered for this document"));
    QCOMPARE(tab->getDocument()->getVersion(), versionBefore);

    pdf::PDFMeasureScaleRepository repository(fixture.context->getDatabase());
    const pdf::PDFDocumentPointer pdf = tab->getDocument()->getDocument();
    const std::optional<PDFMeasureScale> remembered = repository.findDocumentScale(pdf::PDFRepositoryHelper::normalizePath(filePath), pdf->getIdPart(0));
    QVERIFY(remembered);
    QCOMPARE(remembered->getName(), QStringLiteral("Metric 1:100"));

    // The next start of the tool uses the remembered scale
    shell->close();
    AppToolShellFixture::settle();
    QVERIFY(!shell || shell->getState() == PDFDocumentToolShell::State::Closed);
    shell = fixture.openTool(tab, H::toolId());
    AppToolShellFixture::settle();
    gui = H::gui(shell);
    QVERIFY(gui);
    QCOMPARE(gui->getScaleSource(), PDFAppToolGUIMeasure::ScaleSource::Remembered);
    QVERIFY(qAbs(gui->getScale().getScaleFactor() - 100.0) < 1e-9);

    // Review RS7CCORE L8: the use of the remembered scale is its last use (the LRU of 200 documents keeps the scales
    // used lately): an old time of the row becomes the time of the start of the tool
    pdf::PDFDatabaseConnection* connection = fixture.context->getDatabase()->getConnection();
    QVERIFY(connection && !connection->execute("UPDATE measure_document_scale SET last_used = 1").isError());
    shell->close();
    AppToolShellFixture::settle();
    shell = fixture.openTool(tab, H::toolId());
    AppToolShellFixture::settle();
    gui = H::gui(shell);
    QVERIFY(gui);
    QCOMPARE(gui->getScaleSource(), PDFAppToolGUIMeasure::ScaleSource::Remembered);
    QVERIFY(connection->queryInteger("SELECT MIN(last_used) FROM measure_document_scale", -1) > 1);

    // Remember off: the chosen scale is used, the remembered one stays
    shell->getModel()->setValue(QString::fromLatin1(pdf::PDFDocumentToolMeasure::PARAMETER_REMEMBER_SCALE), false);
    AppToolShellFixture::settle();
    gui->setScale(PDFMeasureScale(1.0, "mm", 50.0, "mm", QStringLiteral("Metric 1:50")));
    AppToolShellFixture::settle();
    QCOMPARE(gui->getScaleSource(), PDFAppToolGUIMeasure::ScaleSource::Session);
    QCOMPARE(gui->getScaleSubtitleLabel()->text(), QStringLiteral("Metric 1:50 · not remembered"));
    QCOMPARE(repository.findDocumentScale(pdf::PDFRepositoryHelper::normalizePath(filePath), pdf->getIdPart(0))->getName(), QStringLiteral("Metric 1:100"));
}

void AppToolMeasureTest::scaleFollowsRenamedDocument()
{
    // The file is renamed between two uses of the tool: the scale is remembered for the document, not for its name
    AppToolShellFixture fixture;
    const QString filePath = H::write(fixture.path(QStringLiteral("Identified.pdf")), false, 0);
    pdf::PDFAppDocumentTab* tab = nullptr;
    QPointer<PDFDocumentToolShell> shell = H::open(fixture, filePath, &tab);
    PDFAppToolGUIMeasure* gui = H::gui(shell);
    QVERIFY(gui);
    gui->setScale(H::metric100());
    AppToolShellFixture::settle();
    QCOMPARE(gui->getScaleSource(), PDFAppToolGUIMeasure::ScaleSource::Remembered);
    shell->close();
    AppToolShellFixture::settle();

    // A copy beside the original starts with the default scale, the renamed original with the remembered one
    const QString copyPath = fixture.path(QStringLiteral("Copy.pdf"));
    QVERIFY(QFile::copy(filePath, copyPath));
    gui = H::gui(H::open(fixture, copyPath));
    QVERIFY(gui);
    QCOMPARE(gui->getScaleSource(), PDFAppToolGUIMeasure::ScaleSource::Default);

    const QString renamedPath = fixture.path(QStringLiteral("Renamed.pdf"));
    QVERIFY(QFile::rename(filePath, renamedPath));
    gui = H::gui(H::open(fixture, renamedPath));
    QVERIFY(gui);
    QCOMPARE(gui->getScaleSource(), PDFAppToolGUIMeasure::ScaleSource::Remembered);
    QVERIFY(qAbs(gui->getScale().getScaleFactor() - 100.0) < 1e-9);
}

void AppToolMeasureTest::scaleFromDocument()
{
    // 473:9500, 12.9.2: the one scale of the viewports of the document is the scale ("From the document"); a
    // measurement inside a viewport uses the scale of the viewport, whatever the scale of now
    AppToolShellFixture fixture;
    PDFDocumentToolShell* shell = H::open(fixture, H::write(fixture.path(QStringLiteral("Viewports.pdf")), true, 0));
    PDFAppToolGUIMeasure* gui = H::gui(shell);
    QVERIFY(gui);
    QCOMPARE(gui->getScaleSource(), PDFAppToolGUIMeasure::ScaleSource::Document);
    QVERIFY(qAbs(gui->getScale().getScaleFactor() - 100.0) < 1e-6);
    QCOMPARE(gui->getScaleSubtitleLabel()->text(), QStringLiteral("From the document · defined by the document"));
    QCOMPARE(gui->getScaleButton()->text(), QStringLiteral("From the document"));

    QVERIFY(gui->addMeasurement(0, PDFMeasureKind::Distance, { QPointF(100, 100), QPointF(172, 100) }, PDFAppMeasureDrawKind::Linear));
    gui->setScale(PDFMeasureScale(1.0, "mm", 50.0, "mm", QStringLiteral("Metric 1:50")));
    AppToolShellFixture::settle();
    QCOMPARE(H::rowTexts(gui), QStringList({ QStringLiteral("2.54 m | Length · page 1 · 1:100") }));
}

void AppToolMeasureTest::listClickAfterSignal()
{
    // A click into the list selects its measurement (FM-28) after the signal currentChanged of the selection model,
    // not inside it: Qt reads the selection model after the signal, and the selection runs code of the application
    // (the page of the view, the status text), which may delete the tab (the lifetime sweep reviewmeasure crashed
    // so; CLAUDE.md lifetime)
    AppToolShellFixture fixture;
    PDFDocumentToolShell* shell = H::openSimple(fixture);
    PDFAppToolGUIMeasure* gui = H::gui(shell);
    QVERIFY(gui);
    QVERIFY(gui->addMeasurement(0, PDFMeasureKind::Distance, { QPointF(100, 100), QPointF(172, 100) }, PDFAppMeasureDrawKind::Linear));
    QVERIFY(gui->addMeasurement(0, PDFMeasureKind::Distance, { QPointF(100, 200), QPointF(172, 200) }, PDFAppMeasureDrawKind::Linear));
    AppToolShellFixture::settle();
    QCOMPARE(gui->getSelectedRow(), -1);

    int statusChanges = 0;
    QObject context;
    QObject::connect(gui, &PDFAppToolGUIMeasure::statusTextChanged, &context, [&statusChanges]() { ++statusChanges; });
    pdf::PDFListView* view = gui->getListView();
    QVERIFY(view && view->model() && view->model()->rowCount() == 2);
    view->setCurrentIndex(view->model()->index(1, 0));
    QCOMPARE(statusChanges, 0);
    QCOMPARE(gui->getSelectedRow(), -1);
    AppToolShellFixture::settle();
    QCOMPARE(gui->getSelectedRow(), 1);
}

void AppToolMeasureTest::escapeOrder()
{
    // Owner 2026-11-17 (the order of Redact): Esc ends the points of an unfinished drawing, then the drawing
    // mode, then the selection, then it leaves the tool
    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* tab = nullptr;
    QPointer<PDFDocumentToolShell> shell = H::openSimple(fixture, &tab);
    PDFAppToolGUIMeasure* gui = H::gui(shell);
    QVERIFY(gui);
    pdf::PDFAppMeasureOverlay* overlay = gui->getOverlay();
    QVERIFY(gui->addMeasurement(0, PDFMeasureKind::Distance, { QPointF(100, 100), QPointF(172, 100) }, PDFAppMeasureDrawKind::Linear));
    AppToolShellFixture::settle();
    gui->selectRow(0);
    overlay->addPoint(0, QPointF(300, 300));
    QCOMPARE(overlay->getPoints().size(), size_t(1));

    QWidget* canvas = H::focusCanvas(tab);
    QVERIFY(canvas);
    QTest::keyClick(canvas, Qt::Key_Escape);
    AppToolShellFixture::settle();
    QVERIFY(overlay->getPoints().empty());
    QVERIFY(gui->isDrawing());
    QCOMPARE(gui->getSelectedRow(), 0);

    QCOMPARE(gui->getEscapeModeName(), QStringLiteral("Linear"));
    QTest::keyClick(canvas, Qt::Key_Escape);
    AppToolShellFixture::settle();
    QVERIFY(!gui->isDrawing());
    QVERIFY(!overlay->getInput().has_value());
    QCOMPARE(gui->getSelectedRow(), 0);
    QCOMPARE(gui->getEscapeModeHint(), QStringLiteral("Esc clears the selection"));

    QTest::keyClick(canvas, Qt::Key_Escape);
    AppToolShellFixture::settle();
    QCOMPARE(gui->getSelectedRow(), -1);
    QVERIFY(shell && shell->getState() == PDFDocumentToolShell::State::Editing);

    // A kind of the menu turns the drawing mode on again
    gui->setDrawKind(PDFAppMeasureDrawKind::Angle);
    QVERIFY(gui->isDrawing());
    QCOMPARE(overlay->getInput(), std::optional<PDFAppMeasureDrawKind>(PDFAppMeasureDrawKind::Angle));
    QTest::keyClick(canvas, Qt::Key_Escape);
    AppToolShellFixture::settle();
    QVERIFY(!gui->isDrawing());

    // Nothing is left to end: Esc leaves the tool - with the temporary measurement it asks first (owner 2026-11-20):
    // Keep Measuring, Save and Close (decision 2: Primary, the icon of Save as Annotations), Discard Measurement
    // (RESCUX L2: one measurement) closes it
    QCOMPARE(gui->getMeasurements().size(), size_t(1));
    QTest::keyClick(canvas, Qt::Key_Escape);
    AppToolShellFixture::settle();
    QVERIFY(shell && shell->getState() == PDFDocumentToolShell::State::Editing);
    QPointer<QDialog> question = shell->getCloseQuestion();
    QVERIFY(question && question->isVisible());
    QPushButton* action = question->findChild<QPushButton*>(QStringLiteral("toolCloseAction"));
    QVERIFY(action);
    QCOMPARE(action->text(), QStringLiteral("Save and Close"));
    QVERIFY(action->isDefault());
    QVERIFY(!action->icon().isNull());
    QCOMPARE(shell->getToolbar()->getConfirmText(), QStringLiteral("Save as Annotations"));
    QPushButton* discard = question->findChild<QPushButton*>(QStringLiteral("toolCloseDiscard"));
    QVERIFY(discard);
    QCOMPARE(discard->text(), QStringLiteral("Discard Measurement"));
    discard->click();
    QVERIFY(AppToolShellFixture::waitFor([&shell]() { return !shell || shell->getState() != PDFDocumentToolShell::State::Editing; }));
    fixture.closeMessageBoxes();
}

void AppToolMeasureTest::quitSaveAndCloseThenKeep()
{
    // Owner 2026-11-20, decision 8: Save and Close of the first tab and Keep Measuring of the second cancel the quit -
    // nothing is saved while the quit waits. Owner 2026-11-24: the answer of the first tool is final - the canceled
    // quit keeps the window, the first measurement becomes an annotation (one Undo step) and the first tool closes; the
    // second tool keeps its temporary measurement (its own Keep). When the quit goes on, the measurement becomes an
    // annotation before the question of the unsaved documents; Cancel there keeps the window, the answered tools close.
    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* firstTab = nullptr;
    pdf::PDFAppDocumentTab* secondTab = nullptr;
    QPointer<PDFDocumentToolShell> firstShell = H::openSimple(fixture, &firstTab);
    QPointer<PDFDocumentToolShell> secondShell = H::open(fixture, AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Second_Plan.pdf"), 2), &secondTab);
    QPointer<PDFAppToolGUIMeasure> first = H::gui(firstShell);
    QPointer<PDFAppToolGUIMeasure> second = H::gui(secondShell);
    QVERIFY(first && second);
    QVERIFY(first->addMeasurement(0, PDFMeasureKind::Distance, { QPointF(100, 100), QPointF(172, 100) }, PDFAppMeasureDrawKind::Linear));
    QVERIFY(second->addMeasurement(0, PDFMeasureKind::Distance, { QPointF(100, 100), QPointF(172, 100) }, PDFAppMeasureDrawKind::Linear));
    AppToolShellFixture::settle();

    // Clicks the button of the open question of the tool (A0: the quit has shown it and returned) and settles
    const auto answer = [](QPointer<PDFDocumentToolShell> shell, const QString& buttonName)
    {
        QDialog* question = shell ? shell->getCloseQuestion() : nullptr;
        QPushButton* button = question && question->isVisible() ? question->findChild<QPushButton*>(buttonName) : nullptr;
        if (button)
        {
            button->click();
            AppToolShellFixture::settle();
        }
        return button != nullptr;
    };

    // While the quit asks the second tool, Save and Close of the first one is only remembered by its shell (decision
    // 8): no annotation yet, the measurement is still temporary, no pending edit of the document stands for it
    const int firstUndoCount = AppToolShellFixture::undoCount(firstTab->getDocument());
    pdftest::NestedEventLoopGuard loopGuard;
    QVERIFY(!fixture.window->close());
    QVERIFY(answer(firstShell, QStringLiteral("toolCloseAction")));                 // Save and Close
    QVERIFY(secondShell && secondShell->getCloseQuestion() && secondShell->getCloseQuestion()->isVisible());
    const size_t annotationsDuringWait = H::annotations(firstTab->getDocument()).size();
    const size_t measurementsDuringWait = first->getMeasurements().size();
    const bool isPendingEditDuringWait = firstTab->getDocument()->hasPendingEdits();
    const bool isDeferredDuringWait = firstShell && firstShell->hasDeferredCloseQuestionAction();
    QVERIFY(answer(secondShell, QStringLiteral("toolCloseKeep")));                  // Keep Measuring
    QCOMPARE(annotationsDuringWait, size_t(0));
    QCOMPARE(measurementsDuringWait, size_t(1));
    QVERIFY(!isPendingEditDuringWait);
    QVERIFY(isDeferredDuringWait);

    // The canceled quit keeps the window; the answer of the first tool is applied (one Undo step of the document, an
    // unsaved change) and the first tool closes; the second tool keeps its temporary measurement and nothing of it
    // is in its document
    QVERIFY(fixture.window->isVisible());
    QVERIFY(!pdf::PDFAppLeaveFlow::isRunningIn(fixture.window.data()));
    QVERIFY(!firstShell || firstShell->getState() == PDFDocumentToolShell::State::Closed);
    QVERIFY(!firstTab->getView()->isToolModeActive());
    QCOMPARE(H::annotations(firstTab->getDocument()).size(), size_t(1));
    QCOMPARE(AppToolShellFixture::undoCount(firstTab->getDocument()), firstUndoCount + 1);
    QVERIFY(firstTab->getDocument()->isModified());
    QVERIFY(secondShell && second);
    QCOMPARE(secondShell->getState(), PDFDocumentToolShell::State::Editing);
    QCOMPARE(second->getMeasurements().size(), size_t(1));
    QVERIFY(H::annotations(secondTab->getDocument()).empty());

    // The answer is applied once (RLC2 L-1): a later commit of the pending edits (an undo, a save) writes nothing more
    firstTab->getDocument()->commitPendingEdits();
    AppToolShellFixture::settle();
    QCOMPARE(H::annotations(firstTab->getDocument()).size(), size_t(1));
    QCOMPARE(AppToolShellFixture::undoCount(firstTab->getDocument()), firstUndoCount + 1);

    // The quit goes on with the tool opened again in the first tab: the new measurement is an annotation, when the
    // unsaved documents are asked; Cancel there keeps the window - both tools answered by closing, both close (Save
    // and Close kept its annotation, Discard Measurement discarded the temporary measurement of the second tool)
    firstShell = fixture.openTool(firstTab, H::toolId());
    AppToolShellFixture::settle();
    first = H::gui(firstShell);
    QVERIFY(first && H::waitRead(first));
    QVERIFY(first->addMeasurement(0, PDFMeasureKind::Distance, { QPointF(100, 300), QPointF(172, 300) }, PDFAppMeasureDrawKind::Linear));
    AppToolShellFixture::settle();
    QVERIFY(!fixture.window->close());
    QVERIFY(answer(firstShell, QStringLiteral("toolCloseAction")));
    QVERIFY(answer(secondShell, QStringLiteral("toolCloseDiscard")));
    QWidget* unsaved = nullptr;
    for (QWidget* widget : QApplication::topLevelWidgets())
    {
        unsaved = widget->objectName() == QStringLiteral("quitUnsavedDialog") && widget->isVisible() ? widget : unsaved;
    }
    QVERIFY(unsaved);
    QCOMPARE(H::annotations(firstTab->getDocument()).size(), size_t(2));
    unsaved->findChild<QPushButton*>(QStringLiteral("cancelButton"))->click();
    AppToolShellFixture::settle();
    QVERIFY(fixture.window->isVisible());
    QVERIFY(!firstShell || firstShell->getState() == PDFDocumentToolShell::State::Closed);
    QVERIFY(!secondShell || secondShell->getState() == PDFDocumentToolShell::State::Closed);
    QVERIFY(!firstTab->getView()->isToolModeActive());
    QVERIFY(!secondTab->getView()->isToolModeActive());
    QCOMPARE(H::annotations(firstTab->getDocument()).size(), size_t(2));
    QVERIFY(H::annotations(secondTab->getDocument()).empty());
    fixture.closeMessageBoxes();
}

void AppToolMeasureTest::exportCsv()
{
    // 473:91038: Export CSV - the data of the list (annotations and temporary measurements of every page) in
    // the export dialog, never a run of the tool
    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* tab = nullptr;
    PDFDocumentToolShell* shell = H::openSimple(fixture, &tab);
    PDFAppToolGUIMeasure* gui = H::gui(shell);
    QVERIFY(gui);
    shell->getModel()->setValue(QString::fromLatin1(pdf::PDFDocumentToolMeasure::PARAMETER_STORAGE), QString::fromLatin1(pdf::PDFDocumentToolMeasure::STORAGE_ANNOTATIONS));
    QVERIFY(gui->addMeasurement(1, PDFMeasureKind::Distance, { QPointF(100, 100), QPointF(172, 100) }, PDFAppMeasureDrawKind::Linear));
    AppToolShellFixture::settle();
    QVERIFY(H::waitRead(gui));
    shell->getModel()->setValue(QString::fromLatin1(pdf::PDFDocumentToolMeasure::PARAMETER_STORAGE), QString::fromLatin1(pdf::PDFDocumentToolMeasure::STORAGE_TEMPORARY));
    QVERIFY(gui->addMeasurement(0, PDFMeasureKind::Distance, { QPointF(100, 100), QPointF(100, 172) }, PDFAppMeasureDrawKind::Vertical));
    AppToolShellFixture::settle();
    QCOMPARE(gui->getAnnotations().size(), size_t(1));
    QCOMPARE(gui->getMeasurements().size(), size_t(1));

    // The rows of the data in the order of the pages: the temporary one of page 1, the annotation of page 2
    const QJsonArray rows = gui->createData().value(QString::fromLatin1(pdf::PDFDocumentToolMeasure::DATA_MEASUREMENTS)).toArray();
    QCOMPARE(rows.size(), 2);
    QCOMPARE(rows[0].toObject().value(QStringLiteral("page")).toInt(), 1);
    QCOMPARE(rows[1].toObject().value(QStringLiteral("page")).toInt(), 2);
    QCOMPARE(rows[0].toObject().value(QStringLiteral("text")).toString(), QStringLiteral("0.03 m"));
    QCOMPARE(rows[1].toObject().value(QStringLiteral("text")).toString(), QStringLiteral("0.03 m"));

    const int undoBefore = AppToolShellFixture::undoCount(tab->getDocument());
    gui->getExportButton()->click();
    pdf::PDFAppToolResultDialog* dialog = AppToolShellFixture::waitForWidget<pdf::PDFAppToolResultDialog>();
    QVERIFY(dialog);
    QCOMPARE(dialog->getFacts()->getValue(0), QStringLiteral("1 temporary, 1 annotation"));
    QCOMPARE(dialog->getFacts()->getValue(1), QStringLiteral("Page, Type, Value, Unit, Text, Scale"));
    QCOMPARE(dialog->getFileNameField()->text(), QStringLiteral("Floor_Plan - measurements.csv"));
    dialog->close();
    AppToolShellFixture::settle();
    QCOMPARE(AppToolShellFixture::undoCount(tab->getDocument()), undoBefore);
    QCOMPARE(gui->getMeasurements().size(), size_t(1));
}

void AppToolMeasureTest::framesInBothThemes()
{
    // The frames of 2.2 (471:5490 … 473:92070) in both themes, at 1x and 2x and right-to-left: no pixel of the leak
    // color #A000FF (CLAUDE.md, Fluent); PDF4QT_APP_SCREENSHOTS=<folder> writes them by the frame names. The style of
    // the application (the other cases run without it)
    QApplication::setStyle(new pdf::PDFWidgetStyle());
    const QString folder = qEnvironmentVariable("PDF4QT_APP_SCREENSHOTS");
    auto capture = [](QWidget* window, qreal ratio)
    {
        QImage image(QSize(qCeil(window->width() * ratio), qCeil(window->height() * ratio)), QImage::Format_ARGB32_Premultiplied);
        image.setDevicePixelRatio(ratio);
        image.fill(pdf::PDFStylePainter::color(pdf::PDFThemeColors::BgCanvas));
        QPainter painter(&image);
        window->render(&painter, QPoint(), QRegion(), QWidget::DrawChildren | QWidget::DrawWindowBackground);
        for (QWidget* widget : QApplication::topLevelWidgets())
        {
            if (widget != window && widget->isVisible() && !widget->isAncestorOf(window) && (widget->windowType() == Qt::Popup || widget->windowType() == Qt::Dialog))
            {
                widget->render(&painter, window->mapFromGlobal(widget->mapToGlobal(QPoint(0, 0))), QRegion(), QWidget::DrawChildren);
            }
        }
        painter.end();
        return image;
    };
    auto leakPixels = [&folder, &capture](QWidget* window, const QString& name)
    {
        AppToolShellFixture::settle();
        int count = 0;
        for (const qreal ratio : { 1.0, 2.0 })
        {
            const QImage image = capture(window, ratio);
            count += AppToolShellFixture::countLeakPixels(image);
            if (!folder.isEmpty())
            {
                QDir().mkpath(folder);
                image.save(QDir(folder).absoluteFilePath(name + (ratio > 1.0 ? QStringLiteral("-2x.png") : QStringLiteral(".png"))));
            }
        }
        return count;
    };

    for (const pdf::PDFThemeColors::Scheme scheme : { pdf::PDFThemeColors::Scheme::Light, pdf::PDFThemeColors::Scheme::Dark })
    {
        const QString suffix = scheme == pdf::PDFThemeColors::Scheme::Light ? QStringLiteral("-light") : QStringLiteral("-dark");
        AppToolShellFixture fixture;
        QWidget* window = fixture.window;
        pdf::PDFThemeManager::getInstance()->setScheme(scheme);   // after the context, which applies its theme
        pdf::PDFAppDocumentTab* tab = nullptr;
        PDFDocumentToolShell* shell = H::openSimple(fixture, &tab);
        PDFAppToolGUIMeasure* gui = H::gui(shell);
        QVERIFY(gui);
        QCOMPARE(leakPixels(window, QStringLiteral("review-measure-empty") + suffix), 0);

        gui->getOverlay()->addPoint(0, QPointF(40, 60));
        QCOMPARE(leakPixels(window, QStringLiteral("review-measure-drawing") + suffix), 0);
        gui->setScale(PDFMeasureScale(1.0, "mm", 50.0, "mm", QStringLiteral("Metric 1:50")));
        gui->getOverlay()->addPoint(0, QPointF(260, 60));
        QVERIFY(gui->addMeasurement(0, PDFMeasureKind::Distance, { QPointF(40, 60), QPointF(40, 260) }, PDFAppMeasureDrawKind::Vertical));
        QVERIFY(gui->addMeasurement(0, PDFMeasureKind::Area, { QPointF(60, 80), QPointF(200, 80), QPointF(200, 200), QPointF(60, 200) }, PDFAppMeasureDrawKind::Area));
        QVERIFY(gui->addMeasurement(0, PDFMeasureKind::Perimeter, { QPointF(210, 80), QPointF(280, 80), QPointF(280, 150), QPointF(210, 150) }, PDFAppMeasureDrawKind::Perimeter));
        QVERIFY(gui->addMeasurement(0, PDFMeasureKind::Angle, { QPointF(280, 300), QPointF(200, 300), QPointF(200, 220) }, PDFAppMeasureDrawKind::Angle));
        gui->selectRow(1);
        QCOMPARE(leakPixels(window, QStringLiteral("review-measure") + suffix), 0);

        pdf::PDFAppToolToolbar* toolbar = shell->getToolbar();
        const std::array<std::pair<QToolButton*, QString>, 3> menus = { std::make_pair(gui->getKindButton(), QStringLiteral("review-measure-menus-tool")),
                                                                        std::make_pair(gui->getScaleButton(), QStringLiteral("review-measure-menus-scale")),
                                                                        std::make_pair(gui->getStorageButton(), QStringLiteral("review-measure-menus-store")) };
        for (const auto& [button, name] : menus)
        {
            pdf::PDFAppToolPanelPopup* panel = toolbar->openPanel(button);
            QVERIFY2(panel, qPrintable(name));
            QCOMPARE(leakPixels(window, name + suffix), 0);
            panel->close();
            AppToolShellFixture::settle();
        }

        QApplication::setLayoutDirection(Qt::RightToLeft);
        QCOMPARE(leakPixels(window, QStringLiteral("review-measure-rtl") + suffix), 0);
        QApplication::setLayoutDirection(Qt::LeftToRight);

        gui->startCalibration();
        QCOMPARE(leakPixels(window, QStringLiteral("review-measure-calibrate") + suffix), 0);
        gui->getOverlay()->addPoint(0, QPointF(100, 100));
        gui->getOverlay()->addPoint(0, QPointF(100, 172));
        QVERIFY(AppToolShellFixture::waitFor([gui]() { return gui->getCalibrationDialog() != nullptr; }));
        QCOMPARE(leakPixels(window, QStringLiteral("review-measure-calibrate-dialog") + suffix), 0);
        gui->getCalibrationDialog()->reject();
        AppToolShellFixture::settle();

        QPointer<pdf::PDFAppMeasureScaleDialog> custom = gui->openCustomScaleDialog();
        QVERIFY(custom);
        QCOMPARE(leakPixels(window, QStringLiteral("review-measure-custom-scale") + suffix), 0);
        custom->reject();
        AppToolShellFixture::settle();
        QPointer<pdf::PDFAppMeasureScaleDialog> defaultScale = gui->openDefaultScaleDialog();
        QVERIFY(defaultScale);
        QCOMPARE(leakPixels(window, QStringLiteral("review-measure-default-scale") + suffix), 0);
        defaultScale->reject();
        AppToolShellFixture::settle();
        QPointer<pdf::PDFAppMeasurePresetsDialog> presets = gui->openPresetsDialog();
        QVERIFY(presets);
        QCOMPARE(leakPixels(window, QStringLiteral("review-measure-presets") + suffix), 0);
        presets->reject();
        AppToolShellFixture::settle();

        gui->getExportButton()->click();
        pdf::PDFAppToolResultDialog* dialog = AppToolShellFixture::waitForWidget<pdf::PDFAppToolResultDialog>();
        QVERIFY(dialog);
        QCOMPARE(leakPixels(window, QStringLiteral("review-measure-export") + suffix), 0);
        dialog->close();
        AppToolShellFixture::settle();

        QVERIFY(gui->saveAsAnnotations());
        QVERIFY(H::waitRead(gui));
        QCOMPARE(leakPixels(window, QStringLiteral("review-measure-converted") + suffix), 0);
    }
    pdf::PDFThemeManager::getInstance()->setScheme(pdf::PDFThemeColors::Scheme::Light);
}

void AppToolMeasureTest::figmaToolbarTitles()
{
    // 471:5490 at 1440 px: the whole toolbar - "Measure", "Linear", the scale, "Temporary", "Export CSV" with their
    // titles, Show / the cross / Clear as icons (named for a screen reader), Tutorial, "Close"
    QApplication::setStyle(new pdf::PDFWidgetStyle());
    AppToolShellFixture fixture;
    PDFDocumentToolShell* shell = H::openSimple(fixture);
    PDFAppToolGUIMeasure* gui = H::gui(shell);
    QVERIFY(gui);
    pdf::PDFAppToolToolbar* toolbar = shell->getToolbar();
    QCOMPARE(toolbar->width(), 1440);
    QCOMPARE(toolbar->getCollapseLevel(), 0);
    QCOMPARE(gui->getKindButton()->toolButtonStyle(), Qt::ToolButtonTextBesideIcon);
    QCOMPARE(gui->getKindButton()->text(), QStringLiteral("Linear"));
    QCOMPARE(gui->getStorageButton()->toolButtonStyle(), Qt::ToolButtonTextBesideIcon);
    QCOMPARE(gui->getExportButton()->toolButtonStyle(), Qt::ToolButtonTextBesideIcon);
    QCOMPARE(gui->getExportButton()->text(), QStringLiteral("Export CSV"));
    const std::array<std::pair<QToolButton*, QString>, 3> icons = { std::make_pair(gui->getShowButton(), QStringLiteral("Show measurements")),
                                                                    std::make_pair(gui->getCrossButton(), QStringLiteral("Large cross (C)")),
                                                                    std::make_pair(gui->getClearButton(), QStringLiteral("Clear temporary measurements")) };
    for (const auto& [button, title] : icons)
    {
        QCOMPARE(button->toolButtonStyle(), Qt::ToolButtonIconOnly);
        QCOMPARE(button->accessibleName(), title);
        QCOMPARE(button->toolTip(), title);
    }
    QCOMPARE(toolbar->getCancelButton()->text(), QStringLiteral("Close"));
}

void AppToolMeasureTest::figmaPanelTexts()
{
    // 471:5490: "Remember the scale per document", "Bold", "Italic" (never "Enable"), "10 pt", "100 %", "10 %"; the rows
    // of Units 42 px apart as the rows of Labels (Lengths 312, Areas 354, Angles 396)
    QApplication::setStyle(new pdf::PDFWidgetStyle());
    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* tab = nullptr;
    PDFDocumentToolShell* shell = H::openSimple(fixture, &tab);
    QVERIFY(H::gui(shell));
    QWidget* scaleCard = tab->findChild<QWidget*>(QStringLiteral("measureScaleCard"));
    QWidget* unitsCard = tab->findChild<QWidget*>(QStringLiteral("measureUnitsCard"));
    QWidget* labelsCard = tab->findChild<QWidget*>(QStringLiteral("measureLabelsCard"));
    QVERIFY(scaleCard && unitsCard && labelsCard);
    auto texts = [](QWidget* card)
    {
        QStringList result;
        for (const QCheckBox* checkBox : card->findChildren<QCheckBox*>())
        {
            result << checkBox->text();
        }
        return result;
    };
    QCOMPARE(texts(scaleCard), QStringList({ QStringLiteral("Remember the scale per document") }));
    QCOMPARE(texts(labelsCard), QStringList({ QStringLiteral("Bold"), QStringLiteral("Italic") }));

    const QList<pdf::PDFDoubleSpinBox*> sizes = labelsCard->findChildren<pdf::PDFDoubleSpinBox*>();
    QCOMPARE(sizes.size(), 1);
    QCOMPARE(sizes.front()->getDisplaySuffix(), QStringLiteral("pt"));
    const QList<pdf::PDFSpinBox*> opacities = labelsCard->findChildren<pdf::PDFSpinBox*>();
    QCOMPARE(opacities.size(), 2);
    for (const pdf::PDFSpinBox* opacity : opacities)
    {
        QCOMPARE(opacity->getDisplaySuffix(), QStringLiteral("%"));
    }

    std::vector<int> tops;
    for (const QComboBox* comboBox : unitsCard->findChildren<QComboBox*>())
    {
        tops.push_back(comboBox->mapTo(unitsCard, QPoint(0, 0)).y());
    }
    std::sort(tops.begin(), tops.end());
    QCOMPARE(tops.size(), size_t(3));
    QCOMPARE(tops[1] - tops[0], 42);
    QCOMPARE(tops[2] - tops[1], 42);
}

void AppToolMeasureTest::figmaEmptyStateAtTop()
{
    // 471:5490: "Measurements" / "None yet" at the top of the panel (y 14 of the panel = 104 of the window), the ruler
    // 34 px below the header (empty-list at 55, its icon at +24), the text 6 px below the icon
    QApplication::setStyle(new pdf::PDFWidgetStyle());
    AppToolShellFixture fixture;
    PDFDocumentToolShell* shell = H::openSimple(fixture);
    PDFAppToolGUIMeasure* gui = H::gui(shell);
    QVERIFY(gui);
    QWidget* window = fixture.window;
    QWidget* header = gui->getLeftHeader();
    QWidget* empty = gui->getEmptyCard();
    QVERIFY(empty->isVisible());
    const pdf::PDFIconBadge* icon = empty->findChild<pdf::PDFIconBadge*>();
    const pdf::PDFAppParagraph* text = empty->findChild<pdf::PDFAppParagraph*>();
    QVERIFY(icon && text);
    const int headerBottom = header->mapTo(window, QPoint(0, header->height())).y();
    QCOMPARE(header->mapTo(window, QPoint(0, 0)).y(), 104);
    QCOMPARE(icon->mapTo(window, QPoint(0, 0)).y() - headerBottom, 34);
    QCOMPARE(text->mapTo(window, QPoint(0, 0)).y() - icon->mapTo(window, QPoint(0, icon->height())).y(), 6);
}

void AppToolMeasureTest::figmaListTiles()
{
    // icon-tile 471:6127 … 471:6177: every row has the accent tile (bg/accent-subtle, the accent icon), selected or not
    AppToolShellFixture fixture;
    PDFDocumentToolShell* shell = H::openSimple(fixture);
    PDFAppToolGUIMeasure* gui = H::gui(shell);
    QVERIFY(gui);
    QVERIFY(gui->addMeasurement(0, PDFMeasureKind::Distance, { QPointF(100, 100), QPointF(172, 100) }, PDFAppMeasureDrawKind::Linear));
    QVERIFY(gui->addMeasurement(0, PDFMeasureKind::Angle, { QPointF(172, 100), QPointF(100, 100), QPointF(100, 172) }, PDFAppMeasureDrawKind::Angle));
    gui->selectRow(1);
    AppToolShellFixture::settle();
    for (int row = 0; row < 2; ++row)
    {
        QCOMPARE(gui->getListModel()->index(row).data(pdf::PDFComponentRoles::TileToneRole).toInt(), int(pdf::PDFComponentPainter::TileRowTone::Accent));
    }
}

void AppToolMeasureTest::figmaMenuStatusTexts()
{
    // 471:6294 "Kind of measurement" with the captions "LENGTH", "PERIMETER AND AREA", "ANGLE"; 471:6943 "Scale of the
    // drawing."; 471:7608 "Where new measurements are kept."; a closed menu gives the status of the drawing back
    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* tab = nullptr;
    PDFDocumentToolShell* shell = H::openSimple(fixture, &tab);
    PDFAppToolGUIMeasure* gui = H::gui(shell);
    QVERIFY(gui);
    const QString drawingStatus = tab->getView()->getToolMessage();
    QCOMPARE(drawingStatus, gui->getStatusText());

    const std::array<std::pair<QToolButton*, QString>, 3> menus = { std::make_pair(gui->getKindButton(), QStringLiteral("Kind of measurement")),
                                                                    std::make_pair(gui->getScaleButton(), QStringLiteral("Scale of the drawing.")),
                                                                    std::make_pair(gui->getStorageButton(), QStringLiteral("Where new measurements are kept.")) };
    for (const auto& [button, text] : menus)
    {
        pdf::PDFAppToolPanelPopup* panel = shell->getToolbar()->openPanel(button);
        QVERIFY(panel);
        AppToolShellFixture::settle();
        QCOMPARE(tab->getView()->getToolMessage(), text);
        if (button == gui->getKindButton())
        {
            QStringList captions;
            for (const pdf::PDFLabel* label : panel->findChildren<pdf::PDFLabel*>())
            {
                if (label->text() == label->text().toUpper() && !label->text().isEmpty())
                {
                    captions << label->text();
                }
            }
            QCOMPARE(captions, QStringList({ QStringLiteral("LENGTH"), QStringLiteral("PERIMETER AND AREA"), QStringLiteral("ANGLE") }));
        }
        panel->close();
        AppToolShellFixture::settle();
        QCOMPARE(tab->getView()->getToolMessage(), drawingStatus);
    }
}

void AppToolMeasureTest::figmaExportKeepsSaveAsAnnotations()
{
    // 473:91038 / 473:91414 (designer 17. 11., R7-2): during Export CSV Save as Annotations stays Default while temporary
    // measurements exist - the export is no run of the tool, nothing became Disabled by a result; Close stays Enabled
    AppToolShellFixture fixture;
    PDFDocumentToolShell* shell = H::openSimple(fixture);
    PDFAppToolGUIMeasure* gui = H::gui(shell);
    QVERIFY(gui);
    QVERIFY(gui->addMeasurement(0, PDFMeasureKind::Distance, { QPointF(100, 100), QPointF(172, 100) }, PDFAppMeasureDrawKind::Linear));
    AppToolShellFixture::settle();
    QVERIFY(shell->getToolbar()->getConfirmButton()->isEnabled());
    gui->getExportButton()->click();
    pdf::PDFAppToolResultDialog* dialog = AppToolShellFixture::waitForWidget<pdf::PDFAppToolResultDialog>();
    QVERIFY(dialog);
    AppToolShellFixture::settle();
    QVERIFY(shell->getToolbar()->getConfirmButton()->isEnabled());
    QVERIFY(shell->getToolbar()->getCancelButton()->isEnabled());
    dialog->close();
    AppToolShellFixture::settle();
    QVERIFY(shell->getToolbar()->getConfirmButton()->isEnabled());
}

void AppToolMeasureTest::fixAnnotationsReadInWorker()
{
    // Review RS7CCORE L9: the measurement annotations of a new version are read in one job of a worker thread, never in
    // the GUI thread - right after the change the list still has the annotations read before; the read of the last
    // version is taken (a change cancels the read of the version before)
    AppToolShellFixture fixture;
    PDFDocumentToolShell* shell = H::openSimple(fixture);
    PDFAppToolGUIMeasure* gui = H::gui(shell);
    QVERIFY(gui);
    QVERIFY(gui->getAnnotations().empty());
    shell->getModel()->setValue(QString::fromLatin1(pdf::PDFDocumentToolMeasure::PARAMETER_STORAGE), QString::fromLatin1(pdf::PDFDocumentToolMeasure::STORAGE_ANNOTATIONS));
    shell->getModel()->setValue(QString::fromLatin1(pdf::PDFDocumentToolMeasure::PARAMETER_REMEMBER_SCALE), false);
    AppToolShellFixture::settle();

    // Two versions one after the other, without a pause between them
    QVERIFY(gui->addMeasurement(0, PDFMeasureKind::Distance, { QPointF(100, 100), QPointF(172, 100) }, PDFAppMeasureDrawKind::Linear));
    QVERIFY(gui->isReadingAnnotations());
    QVERIFY(gui->getAnnotations().empty());
    QVERIFY(gui->addMeasurement(1, PDFMeasureKind::Distance, { QPointF(100, 200), QPointF(172, 200) }, PDFAppMeasureDrawKind::Linear));
    QVERIFY(gui->isReadingAnnotations());
    QVERIFY(gui->getAnnotations().empty());

    QVERIFY(H::waitRead(gui));
    QCOMPARE(gui->getAnnotations().size(), size_t(2));
    QCOMPARE(gui->getListModel()->rowCount(), 2);
    QCOMPARE(gui->getLeftHeader()->getSubtitleLabel()->text(), QStringLiteral("0 temporary · 2 stored as annotations"));
}

void AppToolMeasureTest::fixPointsOnPage()
{
    // Review RS7CCORE L4: a measurement lies on its page - a point picked beyond the edge of the page (the next points
    // of a drawing belong to the page of its first point) is placed on the edge of its MediaBox, as MCP refuses a
    // point outside of it (ISO 32000-2, 14.11.2)
    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* tab = nullptr;
    PDFDocumentToolShell* shell = H::openSimple(fixture, &tab);
    PDFAppToolGUIMeasure* gui = H::gui(shell);
    QVERIFY(gui);
    const QRectF mediaBox = tab->getDocument()->getDocument()->getCatalog()->getPage(0)->getMediaBox().normalized();
    pdf::PDFAppMeasureOverlay* overlay = gui->getOverlay();

    overlay->addPoint(0, QPointF(100, 100));
    overlay->addPoint(0, QPointF(mediaBox.right() + 300, mediaBox.bottom() + 50));
    AppToolShellFixture::settle();
    QCOMPARE(gui->getMeasurements().size(), size_t(1));
    QCOMPARE(gui->getMeasurements()[0].points, std::vector<QPointF>({ QPointF(100, 100), QPointF(mediaBox.right(), mediaBox.bottom()) }));

    // A horizontal drawing keeps the height of its first point, its end on the edge
    gui->setDrawKind(PDFAppMeasureDrawKind::Horizontal);
    overlay->addPoint(0, QPointF(200, 300));
    overlay->addPoint(0, QPointF(mediaBox.left() - 40, 500));
    AppToolShellFixture::settle();
    QCOMPARE(gui->getMeasurements().size(), size_t(2));
    QCOMPARE(gui->getMeasurements()[1].points, std::vector<QPointF>({ QPointF(200, 300), QPointF(mediaBox.left(), 300) }));
}

void AppToolMeasureTest::fixCalibrationOwnDialog()
{
    // Review RS7CAPP L3: the picked line of Calibrate Scale… goes to its own dialog (473:6438) - an open Custom Scale…
    // dialog (473:7024) neither takes it nor is changed by it
    AppToolShellFixture fixture;
    PDFDocumentToolShell* shell = H::openSimple(fixture);
    PDFAppToolGUIMeasure* gui = H::gui(shell);
    QVERIFY(gui);
    QPointer<pdf::PDFAppMeasureScaleDialog> custom = gui->openCustomScaleDialog();
    QVERIFY(custom);
    QCOMPARE(custom->getMode(), pdf::PDFAppMeasureScaleDialog::Mode::Custom);

    gui->startCalibration();
    Q_EMIT gui->getOverlay()->calibrationPicked(0, 72.0);
    AppToolShellFixture::settle();
    QPointer<pdf::PDFAppMeasureScaleDialog> calibration = gui->getCalibrationDialog();
    QVERIFY(calibration);
    QVERIFY(calibration != custom);
    QCOMPARE(calibration->getMode(), pdf::PDFAppMeasureScaleDialog::Mode::Calibrate);
    QCOMPARE(calibration->getPaperValueBox()->value(), 25.4);
    QVERIFY(custom && custom->isVisible());
    QCOMPARE(gui->getScaleDialog(), custom.data());

    calibration->reject();
    custom->reject();
    AppToolShellFixture::settle();
}

void AppToolMeasureTest::fixCalibrationCanceled()
{
    // Review RS7CAPP L5: 473:6438 shows the dialog of the calibration with Calibrate on (the status "Enter the real
    // distance between the two picked points."); Cancel ends the calibration as Cancel of 473:6755 does - the
    // drawing goes on with the kind of the toolbar, the scale stays
    AppToolShellFixture fixture;
    PDFDocumentToolShell* shell = H::openSimple(fixture);
    PDFAppToolGUIMeasure* gui = H::gui(shell);
    QVERIFY(gui);
    const PDFMeasureScale scale = gui->getScale();
    gui->startCalibration();
    gui->getOverlay()->addPoint(0, QPointF(100, 100));
    gui->getOverlay()->addPoint(0, QPointF(100, 172));
    QVERIFY(AppToolShellFixture::waitFor([gui]() { return gui->getCalibrationDialog() != nullptr; }));
    QVERIFY(gui->isCalibrating());
    QCOMPARE(gui->getStatusTextWithoutEscape(), QStringLiteral("Enter the real distance between the two picked points."));

    gui->getCalibrationDialog()->reject();
    AppToolShellFixture::settle();
    QVERIFY(!gui->isCalibrating());
    QVERIFY(gui->isDrawing());
    QCOMPARE(gui->getOverlay()->getInput(), std::optional<PDFAppMeasureDrawKind>(PDFAppMeasureDrawKind::Linear));
    QVERIFY(!gui->getScaleButton()->isChecked());
    QCOMPARE(gui->getScale(), scale);
    QCOMPARE(gui->getStatusTextWithoutEscape(), QStringLiteral("Linear: click the first point. Right-click starts over, C shows the large cross."));

    // 473:6755: the zero length says so in the status bar
    gui->startCalibration();
    Q_EMIT gui->getOverlay()->calibrationPicked(0, 0.0);
    AppToolShellFixture::settle();
    QCOMPARE(gui->getStatusTextWithoutEscape(), QStringLiteral("The picked line has a zero length."));
    gui->getZeroLengthDialog()->reject();
    AppToolShellFixture::settle();
    QVERIFY(!gui->isCalibrating());
}

void AppToolMeasureTest::fixCanvasCallout()
{
    // Review RS7CFIGMA L1, 471:5490: the blue callout over the canvas at 20, 20, as wide as the canvas less 2 × 20 -
    // "Pick two points to measure a distance" / "Points snap to the corners and edges of the drawing. Choose another
    // kind of measurement in the toolbar." - in the empty state; it goes with the first point (471:5731) and with the
    // first measurement (471:5975), the other kinds have their titles
    AppToolShellFixture fixture;
    PDFDocumentToolShell* shell = H::openSimple(fixture);
    PDFAppToolGUIMeasure* gui = H::gui(shell);
    QVERIFY(gui);
    pdf::PDFAppMeasureOverlay* overlay = gui->getOverlay();
    QPointer<pdf::PDFAppToolCallout> callout = overlay->getCallout();
    QVERIFY(callout);
    QVERIFY(callout->isVisible());
    QCOMPARE(callout->getTitleLabel()->text(), QStringLiteral("Pick two points to measure a distance"));
    QCOMPARE(callout->getTextLabel()->text(), QStringLiteral("Points snap to the corners and edges of the drawing. Choose another kind of measurement in the toolbar."));
    QCOMPARE(callout->geometry().topLeft(), QPoint(20, 20));
    QCOMPARE(callout->width(), callout->parentWidget()->width() - 40);
    QVERIFY(callout->testAttribute(Qt::WA_TransparentForMouseEvents));

    gui->setDrawKind(PDFAppMeasureDrawKind::Area);
    AppToolShellFixture::settle();
    QCOMPARE(callout->getTitleLabel()->text(), QStringLiteral("Click the corners of a shape to measure its area"));

    // The first point hides it, starting over shows it again
    overlay->addPoint(0, QPointF(100, 100));
    QVERIFY(!callout->isVisible());
    overlay->cancelToolDrag();
    QVERIFY(callout->isVisible());

    // The drawing mode off (Esc) and a measurement hide it
    QVERIFY(gui->handleEscape());
    QVERIFY(!callout->isVisible());
    gui->setDrawKind(PDFAppMeasureDrawKind::Linear);
    QVERIFY(callout->isVisible());
    QVERIFY(gui->addMeasurement(0, PDFMeasureKind::Distance, { QPointF(100, 100), QPointF(172, 100) }, PDFAppMeasureDrawKind::Linear));
    AppToolShellFixture::settle();
    QVERIFY(!callout->isVisible());

    // The callout goes with the tool
    shell->close();
    AppToolShellFixture::settle();
    QVERIFY(!callout);
}

void AppToolMeasureTest::fixSnapMarks()
{
    // Review RS7CFIGMA L2, 471:5731: while drawing only the snapped point is marked (snap-point, a square of 10) -
    // never every snap point of the page (the corners of the page are snap points too)
    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* tab = nullptr;
    PDFDocumentToolShell* shell = H::openSimple(fixture, &tab);
    PDFAppToolGUIMeasure* gui = H::gui(shell);
    QVERIFY(gui);
    pdf::PDFAppMeasureOverlay* overlay = gui->getOverlay();
    QWidget* canvas = AppToolShellFixture::canvasWidget(tab->getView());
    QVERIFY(canvas);

    // The top left corner of the page (a snap point of the page, Table 31 MediaBox)
    const QRectF mediaBox = tab->getDocument()->getDocument()->getCatalog()->getPage(0)->getMediaBox().normalized();
    bool ok = false;
    const QPoint corner = AppToolShellFixture::pageToWidget(tab->getView(), 0, QPointF(mediaBox.left(), mediaBox.bottom()), &ok);
    QVERIFY(ok);
    auto moveTo = [canvas](const QPoint& position)
    {
        QMouseEvent move(QEvent::MouseMove, position, canvas->mapToGlobal(position), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
        QCoreApplication::sendEvent(canvas, &move);
    };
    QVERIFY(AppToolShellFixture::waitFor([&]() { moveTo(corner + QPoint(2, 2)); return overlay->getSnapMarks().size() == 1; }));
    const std::vector<QRectF> marks = overlay->getSnapMarks();
    QCOMPARE(marks.front().size(), QSizeF(10, 10));
    QVERIFY((marks.front().center() - QPointF(corner)).manhattanLength() <= 2.0);

    // What the overlay draws over the canvas lies inside of the mark: no other snap point
    QImage image(canvas->size(), QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    {
        QPainter painter(&image);
        overlay->drawPostRendering(&painter, image.rect());
    }
    const QRect allowed = marks.front().toAlignedRect().adjusted(-2, -2, 2, 2);
    int drawnPixels = 0;
    int outsidePixels = 0;
    for (int y = 0; y < image.height(); ++y)
    {
        for (int x = 0; x < image.width(); ++x)
        {
            if (qAlpha(image.pixel(x, y)) > 0)
            {
                ++drawnPixels;
                outsidePixels += allowed.contains(x, y) ? 0 : 1;
            }
        }
    }
    QVERIFY(drawnPixels > 0);
    QCOMPARE(outsidePixels, 0);

    // A shape: its first corner is the close target (471:6681, a ring of 14) besides the snapped point
    gui->setDrawKind(PDFAppMeasureDrawKind::Area);
    overlay->addPoint(0, QPointF(100, 100));
    overlay->addPoint(0, QPointF(200, 100));
    QCOMPARE(overlay->getSnapMarks().front().size(), QSizeF(14, 14));
}

void AppToolMeasureTest::fixLabelsBeside()
{
    // Review RS7CFIGMA L3, L4: the label of a horizontal line lies above it (471:6681: 2 above), of the line being drawn
    // below it (471:5731: 6 below), of a vertical line at its right (471:6681: 8 right, centered), of a slanted line on
    // its middle (471:5975); the live label of a shape "Click the first point or press Enter to close · A = …" lies 8
    // above the middle of its first edge (471:6681)
    AppToolShellFixture fixture;
    PDFDocumentToolShell* shell = H::openSimple(fixture);
    PDFAppToolGUIMeasure* gui = H::gui(shell);
    QVERIFY(gui);
    pdf::PDFAppMeasureOverlay* overlay = gui->getOverlay();
    const QTransform matrix(1.0, 0.0, 0.0, -1.0, 0.0, 1000.0);   // the page y up, the device y down

    pdf::PDFAppMeasureShape horizontal;
    horizontal.kind = PDFMeasureKind::Distance;
    horizontal.points = { QPointF(100, 100), QPointF(172, 100) };
    horizontal.text = QStringLiteral("11.20 m");
    const QRectF above = overlay->getLabelRect(horizontal, matrix, false);
    QVERIFY(qAbs(above.bottom() - (900.0 - 2.0)) < 0.01);
    QVERIFY(qAbs(above.center().x() - 136.0) < 0.01);
    const QRectF below = overlay->getLabelRect(horizontal, matrix, true);
    QVERIFY(qAbs(below.top() - (900.0 + 6.0)) < 0.01);

    pdf::PDFAppMeasureShape vertical = horizontal;
    vertical.points = { QPointF(100, 100), QPointF(100, 172) };
    const QRectF right = overlay->getLabelRect(vertical, matrix, false);
    QVERIFY(qAbs(right.left() - (100.0 + 8.0)) < 0.01);
    QVERIFY(qAbs(right.center().y() - 864.0) < 0.01);

    pdf::PDFAppMeasureShape slanted = horizontal;
    slanted.points = { QPointF(100, 100), QPointF(172, 172) };
    QVERIFY((overlay->getLabelRect(slanted, matrix, false).center() - QPointF(136.0, 864.0)).manhattanLength() < 0.01);

    // The size of a label is in points of the screen, the same at every zoom of the page (owner 2026-12-24): 10 pt with
    // 96 pixels per inch are 13 pixels, the line of a font is at most twice as high; 20 pt make it larger
    const QTransform small(0.1, 0.0, 0.0, -0.1, 0.0, 1000.0);
    const QTransform large(8.0, 0.0, 0.0, -8.0, 0.0, 9000.0);
    const QSizeF size = overlay->getLabelRect(slanted, matrix, false).size();
    QVERIFY(size.height() >= 13.0 && size.height() <= 2 * 13.0 + 3.0);
    QCOMPARE(overlay->getLabelRect(slanted, small, false).size(), size);
    QCOMPARE(overlay->getLabelRect(slanted, large, false).size(), size);
    shell->getModel()->setValue(QString::fromLatin1(pdf::PDFDocumentToolMeasure::PARAMETER_FONT_SIZE), 20.0);
    AppToolShellFixture::settle();
    QVERIFY(overlay->getLabelRect(slanted, large, false).height() > size.height() * 1.5);
    shell->getModel()->setValue(QString::fromLatin1(pdf::PDFDocumentToolMeasure::PARAMETER_FONT_SIZE), 10.0);
    AppToolShellFixture::settle();

    // The live label of an area of 3 corners in square inches: half of a square of 72 pt = 0.50 sq. in
    shell->getModel()->setValue(QString::fromLatin1(pdf::PDFDocumentToolMeasure::PARAMETER_AREA_UNIT), QStringLiteral("sqin"));
    gui->setDrawKind(PDFAppMeasureDrawKind::Area);
    AppToolShellFixture::settle();
    overlay->addPoint(0, QPointF(100, 100));
    overlay->addPoint(0, QPointF(172, 100));
    QCOMPARE(overlay->getPreviewLabelText(), overlay->getPreviewText());
    overlay->addPoint(0, QPointF(172, 172));
    // 471:6681 without the key; the text with Enter is a deliberate deviation (owner 2026-12-24)
    QCOMPARE(overlay->getPreviewLabelText(), QStringLiteral("Click the first point or press Enter to close · A = 0.50 sq. in"));

    pdf::PDFAppMeasureShape shape;
    shape.kind = PDFMeasureKind::Area;
    shape.points = { QPointF(100, 100), QPointF(172, 100), QPointF(172, 172) };
    shape.text = overlay->getPreviewLabelText();
    const QRectF shapeLabel = overlay->getLabelRect(shape, matrix, true);
    QVERIFY(qAbs(shapeLabel.bottom() - (900.0 - 8.0)) < 0.01);
    QVERIFY(qAbs(shapeLabel.center().x() - 136.0) < 0.01);
}

void AppToolMeasureTest::scaleDialogFieldsNotCut()
{
    // Owner 2026-11-20 (screenshot of Default Scale): the unit combos of "Distance on the paper" and "Real
    // distance" were cut at the trailing edge - the shared field row fixed the value with its unit to one field
    // width (140). 473:6438: the value 130 and the unit 90 side by side, both whole inside of the card
    AppToolShellFixture fixture;
    PDFDocumentToolShell* shell = H::openSimple(fixture);
    PDFAppToolGUIMeasure* gui = H::gui(shell);
    QVERIFY(gui);

    QPointer<pdf::PDFAppMeasureScaleDialog> dialog = gui->openDefaultScaleDialog();
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->isVisible());
    AppToolShellFixture::settle();

    for (QWidget* field : std::initializer_list<QWidget*>{ dialog->getPaperValueBox(), dialog->getPaperUnitBox(),
                                                          dialog->getRealValueBox(), dialog->getRealUnitBox() })
    {
        QVERIFY(field);
        QWidget* controls = field->parentWidget();
        QVERIFY(controls);
        const QRect inControls = QRect(field->mapTo(controls, QPoint(0, 0)), field->size());
        QVERIFY2(controls->rect().contains(inControls), qPrintable(field->objectName()));

        // The whole field is visible in the dialog: none of its parents cuts it
        const QRect inDialog = QRect(field->mapTo(dialog, QPoint(0, 0)), field->size());
        QVERIFY2(dialog->rect().contains(inDialog), qPrintable(field->objectName()));
        for (QWidget* parent = controls; parent && parent != dialog; parent = parent->parentWidget())
        {
            const QRect inParent = QRect(field->mapTo(parent, QPoint(0, 0)), field->size());
            QVERIFY2(parent->rect().contains(inParent), qPrintable(field->objectName() + QStringLiteral(" in ") + parent->objectName()));
        }
    }
    QCOMPARE(dialog->getPaperValueBox()->width(), 130);
    QCOMPARE(dialog->getPaperUnitBox()->width(), 90);

    dialog->reject();
    AppToolShellFixture::settle();
}

void AppToolMeasureTest::fixPanelFields()
{
    // Review RS7CFIGMA L5, 471:5490: Font "Inter" (the font of the theme is the default), the combos of Units 150, Font
    // 170, Size 110 with "10" (no decimals), the opacities 100; 471:6681: the hint of the temporary measurements right
    // under the rows (10 below the list, which is as high as its rows)
    QApplication::setStyle(new pdf::PDFWidgetStyle());
    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* tab = nullptr;
    PDFDocumentToolShell* shell = H::openSimple(fixture, &tab);
    PDFAppToolGUIMeasure* gui = H::gui(shell);
    QVERIFY(gui);
    QCOMPARE(gui->getFontBox()->currentText(), QStringLiteral("Inter"));
    QCOMPARE(gui->getFontBox()->currentIndex(), 0);
    QCOMPARE(gui->getFontBox()->width(), 170);
    QVERIFY(gui->getFontBox()->itemData(0).toString().isEmpty());
    int interItems = 0;
    for (int i = 0; i < gui->getFontBox()->count(); ++i)
    {
        interItems += gui->getFontBox()->itemText(i).compare(QStringLiteral("Inter"), Qt::CaseInsensitive) == 0 ? 1 : 0;
    }
    QCOMPARE(interItems, 1);

    QWidget* unitsCard = tab->findChild<QWidget*>(QStringLiteral("measureUnitsCard"));
    QWidget* labelsCard = tab->findChild<QWidget*>(QStringLiteral("measureLabelsCard"));
    QVERIFY(unitsCard && labelsCard);
    const QList<QComboBox*> units = unitsCard->findChildren<QComboBox*>();
    QCOMPARE(units.size(), 3);
    for (const QComboBox* comboBox : units)
    {
        QCOMPARE(comboBox->width(), 150);
    }
    const QList<pdf::PDFDoubleSpinBox*> sizes = labelsCard->findChildren<pdf::PDFDoubleSpinBox*>();
    QCOMPARE(sizes.size(), 1);
    QCOMPARE(sizes.front()->width(), 110);
    QCOMPARE(sizes.front()->textFromValue(sizes.front()->value()), QStringLiteral("10"));
    for (const pdf::PDFSpinBox* opacity : labelsCard->findChildren<pdf::PDFSpinBox*>())
    {
        QCOMPARE(opacity->width(), 100);
    }

    QVERIFY(!gui->getListHint()->isVisible());
    QVERIFY(gui->addMeasurement(0, PDFMeasureKind::Distance, { QPointF(100, 100), QPointF(172, 100) }, PDFAppMeasureDrawKind::Linear));
    QVERIFY(gui->addMeasurement(0, PDFMeasureKind::Distance, { QPointF(100, 200), QPointF(172, 200) }, PDFAppMeasureDrawKind::Linear));
    AppToolShellFixture::settle();
    QWidget* window = fixture.window;
    pdf::PDFListView* view = gui->getListView();
    pdf::PDFAppParagraph* hint = gui->getListHint();
    QVERIFY(hint->isVisible());

    // Owner 2026-11-20 (decision 3, Figma 473:6603 changed to it): the measurements live while the tool is open
    QCOMPARE(hint->text(), QStringLiteral("Temporary measurements are lost when the tool is closed. Save them as annotations to keep them in the document."));
    QCOMPARE(view->height(), view->sizeHint().height());
    const int rowsHeight = 2 * (view->sizeHintForRow(0) + 2 * view->spacing());
    QVERIFY2(view->height() >= rowsHeight && view->height() <= rowsHeight + 24, qPrintable(QString::number(view->height())));
    QCOMPARE(hint->mapTo(window, QPoint(0, 0)).y() - view->mapTo(window, QPoint(0, view->height())).y(), 10);
}

void AppToolMeasureTest::closeBesideFirstPoint_data()
{
    QTest::addColumn<int>("kind");
    QTest::addColumn<int>("rotate");
    QTest::addColumn<qreal>("pixelsPerPoint");

    for (const PDFAppMeasureDrawKind kind : { PDFAppMeasureDrawKind::Perimeter, PDFAppMeasureDrawKind::Area })
    {
        const char* name = kind == PDFAppMeasureDrawKind::Perimeter ? "perimeter" : "area";
        for (const int rotate : { 0, 90 })
        {
            for (const qreal pixelsPerPoint : { 1.0, 2.0 })
            {
                QTest::addRow("%s rotate %d zoom %d", name, rotate, int(pixelsPerPoint)) << int(kind) << rotate << pixelsPerPoint;
            }
        }
    }
}

void AppToolMeasureTest::closeBesideFirstPoint()
{
    // Owner 2026-12-24: "one never hits the first point with the mouse, it should snap". A click 12.7 pixels beside the
    // first corner (outside of its ring of 14 across and of the 10 of the other snap points) closes the shape by
    // exactly this corner, right after the click of the third corner - no scroll and no zoom in between; a click 14.9
    // pixels beside it is a new corner
    QFETCH(int, kind);
    QFETCH(int, rotate);
    QFETCH(qreal, pixelsPerPoint);
    const PDFAppMeasureDrawKind drawKind = PDFAppMeasureDrawKind(kind);

    MeasureShapeDrawing drawing;
    QVERIFY(drawing.open(rotate, pixelsPerPoint, drawKind));
    const QPoint inside = drawing.first() + QPoint(9, -9);
    const QPoint outside = drawing.first() + QPoint(11, -10);

    drawing.click(drawing.first());
    drawing.click(drawing.second());
    drawing.click(drawing.third());
    QCOMPARE(drawing.overlay->getPoints().size(), size_t(3));
    const QPointF firstCorner = drawing.overlay->getPoints().front();
    QCOMPARE(drawing.device(firstCorner), drawing.first());

    // While snapped, the preview is the closed shape
    const QString text = MeasureShapeDrawing::triangleText(drawKind, pixelsPerPoint);
    drawing.move(outside);
    QVERIFY(!drawing.overlay->isCloseSnapped());
    QVERIFY(drawing.overlay->getPreviewText() != text);
    drawing.move(inside);
    QVERIFY(drawing.overlay->isCloseSnapped());
    QCOMPARE(drawing.overlay->getPreviewText(), text);

    drawing.click(outside);
    AppToolShellFixture::settle();
    QCOMPARE(drawing.overlay->getPoints().size(), size_t(4));
    QCOMPARE(drawing.device(drawing.overlay->getPoints().back()), outside);
    QVERIFY(drawing.values().isEmpty());

    // The same triangle without the fourth corner
    QTest::mouseClick(drawing.canvas, Qt::RightButton, Qt::NoModifier, outside);
    QVERIFY(drawing.overlay->getPoints().empty());
    drawing.click(drawing.first());
    drawing.click(drawing.second());
    drawing.click(drawing.third());
    drawing.click(inside);
    AppToolShellFixture::settle();
    QVERIFY(drawing.overlay->getPoints().empty());
    QCOMPARE(drawing.values(), QStringList({ text }));

    // Exactly the first corner: a closed polyline of a perimeter repeats it, an area has its 3 corners
    const std::vector<QPointF>& points = drawing.gui->getMeasurements().front().points;
    QCOMPARE(points.size(), drawKind == PDFAppMeasureDrawKind::Perimeter ? size_t(4) : size_t(3));
    QVERIFY(points.front().x() == firstCorner.x() && points.front().y() == firstCorner.y());
}

void AppToolMeasureTest::closeBeforeOtherSnapPoints()
{
    // The first corner 12 pixels beside the center of the page (a snap point): a click 4 pixels from the center and 8
    // from the first corner takes the center, while the shape cannot be closed, and closes the shape afterwards
    MeasureShapeDrawing drawing;
    QVERIFY(drawing.open(0, 1.0, PDFAppMeasureDrawKind::Area));
    const QPoint center = drawing.device(MeasureShapeDrawing::PAGE_CENTER);
    const QPoint first = center + QPoint(12, 0);
    const QPoint between = center + QPoint(4, 0);
    drawing.click(first);
    drawing.click(first + QPoint(100, 0));
    QCOMPARE(drawing.overlay->getPoints().size(), size_t(2));

    // Two corners: the first one does not attract, also after the snap data have been built again (a zoom)
    const QPoint besideFirst = first + QPoint(4, 0);
    for (int i = 0; i < 2; ++i)
    {
        drawing.move(between);
        QVERIFY(!drawing.overlay->isCloseSnapped());
        QCOMPARE(drawing.overlay->getSnapMarks().size(), size_t(2));
        QCOMPARE(drawing.overlay->getSnapMarks().back().center().toPoint(), center);
        drawing.move(besideFirst);
        QCOMPARE(drawing.overlay->getSnapMarks().size(), size_t(1));

        QVERIFY(drawing.zoom(2.0));
        QVERIFY(drawing.zoom(1.0));
        QCOMPARE(drawing.device(MeasureShapeDrawing::PAGE_CENTER), center);
    }

    drawing.click(first + QPoint(100, 100));
    QCOMPARE(drawing.overlay->getPoints().size(), size_t(3));
    const QPointF firstCorner = drawing.overlay->getPoints().front();
    drawing.move(between);
    QCOMPARE(drawing.overlay->getSnapMarks().size(), size_t(1));
    QCOMPARE(drawing.overlay->getSnapMarks().front().center().toPoint(), first);
    drawing.click(between);
    AppToolShellFixture::settle();

    // 100 x 100 / 2 pt² = 0.96 sq. in
    QCOMPARE(drawing.values(), QStringList({ QStringLiteral("A = 0.96 sq. in") }));
    QCOMPARE(drawing.gui->getMeasurements().front().points.size(), size_t(3));
    QCOMPARE(drawing.gui->getMeasurements().front().points.front(), firstCorner);
}

void AppToolMeasureTest::closeByEnter_data()
{
    QTest::addColumn<int>("kind");
    QTest::addColumn<int>("key");
    QTest::addColumn<int>("modifiers");

    // The Enter of the numeric keypad comes with the modifier of the keypad
    QTest::newRow("perimeter Return") << int(PDFAppMeasureDrawKind::Perimeter) << int(Qt::Key_Return) << int(Qt::NoModifier);
    QTest::newRow("area Return") << int(PDFAppMeasureDrawKind::Area) << int(Qt::Key_Return) << int(Qt::NoModifier);
    QTest::newRow("perimeter keypad") << int(PDFAppMeasureDrawKind::Perimeter) << int(Qt::Key_Enter) << int(Qt::KeypadModifier);
    QTest::newRow("area keypad") << int(PDFAppMeasureDrawKind::Area) << int(Qt::Key_Enter) << int(Qt::KeypadModifier);
}

void AppToolMeasureTest::closeByEnter()
{
    // Owner 2026-12-24: the key joins the last corner with the first one, wherever the mouse is - its place is no
    // corner. The clicks on the canvas give it the focus (it was on a button of the toolbar), so the key comes there
    QFETCH(int, kind);
    QFETCH(int, key);
    QFETCH(int, modifiers);
    const PDFAppMeasureDrawKind drawKind = PDFAppMeasureDrawKind(kind);

    MeasureShapeDrawing drawing;
    QVERIFY(drawing.open(0, 1.0, drawKind));
    QVERIFY(H::focusCanvas(drawing.tab));
    drawing.gui->getKindButton()->setFocus();
    QVERIFY(!drawing.canvas->hasFocus());

    drawing.click(drawing.first());
    drawing.click(drawing.second());
    drawing.click(drawing.third());
    QVERIFY(drawing.canvas->hasFocus());
    drawing.move(drawing.first() + QPoint(40, 170));

    QTest::keyClick(QApplication::focusWidget(), Qt::Key(key), Qt::KeyboardModifiers(modifiers));

    // The measurement comes from the event loop, as by the click
    QVERIFY(drawing.overlay->getPoints().empty());
    QVERIFY(drawing.values().isEmpty());
    AppToolShellFixture::settle();
    QCOMPARE(drawing.values(), QStringList({ MeasureShapeDrawing::triangleText(drawKind, 1.0) }));
    QCOMPARE(drawing.gui->getMeasurements().front().points.size(), drawKind == PDFAppMeasureDrawKind::Perimeter ? size_t(4) : size_t(3));

    // The drawing mode goes on, another Enter makes nothing
    QVERIFY(drawing.gui->isDrawing());
    QTest::keyClick(drawing.canvas, Qt::Key(key), Qt::KeyboardModifiers(modifiers));
    AppToolShellFixture::settle();
    QCOMPARE(drawing.values().size(), 1);
}

void AppToolMeasureTest::enterWithoutShapeToClose()
{
    // With too few corners Enter changes nothing in the drawing and nobody under it gets the key; without a drawing and
    // with the kinds of a fixed number of points the overlay leaves the key to the others (it keeps its meaning)
    MeasureShapeDrawing drawing;
    QVERIFY(drawing.open(0, 1.0, PDFAppMeasureDrawKind::Area));
    QVERIFY(H::focusCanvas(drawing.tab));

    auto isTaken = [&drawing](Qt::KeyboardModifiers modifiers)
    {
        QKeyEvent shortcutOverride(QEvent::ShortcutOverride, Qt::Key_Return, modifiers);
        shortcutOverride.ignore();
        drawing.overlay->shortcutOverrideEvent(drawing.canvas, &shortcutOverride);
        QKeyEvent press(QEvent::KeyPress, Qt::Key_Return, modifiers);
        press.ignore();
        drawing.overlay->keyPressEvent(drawing.canvas, &press);
        return shortcutOverride.isAccepted() == press.isAccepted() ? int(press.isAccepted()) : -1;
    };

    QCOMPARE(isTaken(Qt::NoModifier), 0);
    const std::array<QPoint, 2> corners = { drawing.first(), drawing.second() };
    for (size_t i = 0; i < corners.size(); ++i)
    {
        drawing.click(corners[i]);
        const std::vector<QPointF> points = drawing.overlay->getPoints();
        QCOMPARE(points.size(), i + 1);
        QTest::keyClick(drawing.canvas, Qt::Key_Return);
        QTest::keyClick(drawing.canvas, Qt::Key_Enter, Qt::KeypadModifier);
        AppToolShellFixture::settle();
        QCOMPARE(drawing.overlay->getPoints(), points);
        QCOMPARE(isTaken(Qt::NoModifier), 1);
    }

    // Ctrl+Enter is the key of the shell, also for a shape, which can be closed
    drawing.click(drawing.third());
    QVERIFY(drawing.overlay->canCloseShape());
    QCOMPARE(isTaken(Qt::ControlModifier), 0);
    QCOMPARE(drawing.overlay->getPoints().size(), size_t(3));

    const std::array<std::pair<PDFAppMeasureDrawKind, size_t>, 2> kinds = { std::make_pair(PDFAppMeasureDrawKind::Linear, size_t(1)), std::make_pair(PDFAppMeasureDrawKind::Angle, size_t(2)) };
    for (const auto& [kind, count] : kinds)
    {
        drawing.gui->setDrawKind(kind);
        AppToolShellFixture::settle();
        for (size_t i = 0; i < count; ++i)
        {
            drawing.click(corners[i]);
        }
        QCOMPARE(isTaken(Qt::NoModifier), 0);
        QTest::keyClick(drawing.canvas, Qt::Key_Return);
        AppToolShellFixture::settle();
        QCOMPARE(drawing.overlay->getPoints().size(), count);
    }
    QVERIFY(drawing.values().isEmpty());
}

void AppToolMeasureTest::closeDegenerateShapes()
{
    // A click on the first of two corners adds nothing: neither a measurement of nothing nor a corner in the first one
    MeasureShapeDrawing drawing;
    QVERIFY(drawing.open(0, 1.0, PDFAppMeasureDrawKind::Perimeter));
    drawing.click(drawing.first());
    drawing.click(drawing.first() + QPoint(90, 0));
    drawing.click(drawing.first());
    AppToolShellFixture::settle();
    QCOMPARE(drawing.overlay->getPoints().size(), size_t(2));
    QVERIFY(drawing.values().isEmpty());

    // Three different corners in one line are a shape (PDFMeasureGeometry::normalizePoints): there and back 360 pt
    drawing.click(drawing.second());
    drawing.click(drawing.first() + QPoint(-5, 5));
    AppToolShellFixture::settle();
    QCOMPARE(drawing.values(), QStringList({ QStringLiteral("p = 5.00 in") }));

    // The most corners of a shape: one more is refused, the shape is closed still (a zigzag of 200 corners)
    const int maximum = pdf::PDFDocumentToolMeasure::MAXIMUM_POINT_COUNT;
    for (int i = 0; i <= maximum; ++i)
    {
        drawing.overlay->addPoint(0, QPointF(100.0 + i, i % 2 == 0 ? 100.0 : 200.0));
    }
    QCOMPARE(drawing.overlay->getPoints().size(), size_t(maximum));
    QVERIFY(drawing.overlay->closeShape());
    AppToolShellFixture::settle();
    QCOMPARE(drawing.gui->getMeasurements().size(), size_t(2));
    QCOMPARE(drawing.gui->getMeasurements().back().points.size(), size_t(maximum + 1));
}

void AppToolMeasureTest::closeRingStates()
{
    // The ring of the first corner (471:6681, 14 across) is empty, while a click there closes nothing, and filled with
    // bg/accent, while a click closes the shape; the square of the snapped point does not cover it. Both themes.
    for (const pdf::PDFThemeColors::Scheme scheme : { pdf::PDFThemeColors::Scheme::Light, pdf::PDFThemeColors::Scheme::Dark })
    {
        MeasureShapeDrawing drawing;
        pdf::PDFThemeManager::getInstance()->setScheme(scheme);   // after the context, which applies its theme
        QVERIFY(drawing.open(0, 1.0, PDFAppMeasureDrawKind::Area));
        drawing.click(drawing.first());
        drawing.click(drawing.second());
        drawing.click(drawing.third());

        // Between the dot of the corner (a radius of 3) and the line of the ring (7), outside of the shape
        const QPoint inRing = drawing.first() + QPoint(-5, -1);
        const QPoint onRing = drawing.first() + QPoint(-7, 0);
        drawing.move(drawing.first() + QPoint(40, 170));
        QCOMPARE(drawing.overlay->getSnapMarks().size(), size_t(1));
        const QImage open = drawing.drawn();
        QCOMPARE(qAlpha(open.pixel(inRing)), 0);
        QVERIFY(qAlpha(open.pixel(onRing)) > 0);

        drawing.move(drawing.first() + QPoint(5, 5));
        QCOMPARE(drawing.overlay->getSnapMarks().size(), size_t(1));
        QCOMPARE(drawing.overlay->getSnapMarks().front().size(), QSizeF(14, 14));
        const QImage closing = drawing.drawn();
        QCOMPARE(closing.pixelColor(inRing), pdf::PDFThemeManager::getInstance()->getColor(pdf::PDFThemeColors::BgAccent));
        QVERIFY(qAlpha(closing.pixel(onRing)) > 0);
    }
    pdf::PDFThemeManager::getInstance()->setScheme(pdf::PDFThemeColors::Scheme::Light);
}

void AppToolMeasureTest::closeTexts()
{
    // The texts name the key (owner 2026-12-24, a deliberate deviation from 471:6681 and 471:6294, which know only the
    // first point); with too few corners the status text says how many a shape needs
    MeasureShapeDrawing drawing;
    QVERIFY(drawing.open(0, 1.0, PDFAppMeasureDrawKind::Area));
    const QString missing = QStringLiteral("Area: click the next corner. A shape needs at least 3 corners. Right-click starts over.");
    const QString closing = QStringLiteral("Area: click the next corner. Press Enter or click the first point to close the shape. Right-click starts over.");

    drawing.click(drawing.first());
    AppToolShellFixture::settle();
    QVERIFY(drawing.tab->getView()->getToolMessage().startsWith(missing));

    // Two corners and the cursor have a value, but nothing closes them yet
    drawing.click(drawing.second());
    drawing.move(drawing.third());
    AppToolShellFixture::settle();
    QVERIFY(drawing.tab->getView()->getToolMessage().startsWith(missing + QStringLiteral(" A = 2.34 sq. in")));
    QCOMPARE(drawing.overlay->getPreviewLabelText(), QStringLiteral("A = 2.34 sq. in"));

    drawing.click(drawing.third());
    drawing.move(drawing.first());
    AppToolShellFixture::settle();
    QVERIFY(drawing.tab->getView()->getToolMessage().startsWith(closing + QStringLiteral(" A = 2.34 sq. in")));
    QCOMPARE(drawing.overlay->getPreviewLabelText(), QStringLiteral("Click the first point or press Enter to close · A = 2.34 sq. in"));

    for (const PDFAppMeasureDrawKind kind : { PDFAppMeasureDrawKind::Perimeter, PDFAppMeasureDrawKind::Area })
    {
        QCOMPARE(drawing.gui->getKindRow(kind)->getDescription(), QStringLiteral("Click the corners, then the first point or Enter"));
    }
}

void AppToolMeasureTest::projectionOfLastPoint()
{
    // The projection of the last point on a line of the page (its left edge) is a snap point right after the click,
    // without a scroll or a zoom, as in the pick tool of the view; it goes with the drawing
    MeasureShapeDrawing drawing;
    QVERIFY(drawing.open(0, 1.0, PDFAppMeasureDrawKind::Linear));
    const QPoint point = drawing.first();
    const QPoint projection(drawing.device(QPointF(0.0, 0.0)).x(), point.y());
    const QPoint beside = projection + QPoint(4, 4);

    drawing.move(beside);
    QVERIFY(drawing.overlay->getSnapMarks().empty());
    drawing.click(point);
    drawing.move(beside);
    QCOMPARE(drawing.overlay->getSnapMarks().size(), size_t(1));
    QVERIFY((drawing.overlay->getSnapMarks().front().center() - QPointF(projection)).manhattanLength() <= 1.0);

    // The right button starts over; another kind starts over too
    QTest::mouseClick(drawing.canvas, Qt::RightButton, Qt::NoModifier, beside);
    QVERIFY(drawing.overlay->getSnapMarks().empty());
    drawing.click(point);
    drawing.move(beside);
    QCOMPARE(drawing.overlay->getSnapMarks().size(), size_t(1));
    drawing.gui->setDrawKind(PDFAppMeasureDrawKind::Angle);
    QVERIFY(drawing.overlay->getPoints().empty());
    drawing.move(beside);
    QVERIFY(drawing.overlay->getSnapMarks().empty());

    // The end of a measurement
    drawing.gui->setDrawKind(PDFAppMeasureDrawKind::Linear);
    drawing.click(point);
    drawing.click(point + QPoint(50, 60));
    AppToolShellFixture::settle();
    QCOMPARE(drawing.values().size(), 1);
    drawing.move(beside);
    QVERIFY(drawing.overlay->getSnapMarks().empty());
}

void AppToolMeasureTest::retireOverlayLeavesCanvasAtOnce()
{
    // Step A (retire steps 2-9): the overlay is retired with its tool; its input and draw interfaces
    // leave the canvas at once (tokens), not at its later deletion - a click in between reaches no inert overlay -,
    // its callout of the canvas area goes with it (setOwner), nothing from the theme or the proxy reaches it
    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* tab = nullptr;
    PDFDocumentToolShell* shell = H::openSimple(fixture, &tab);
    PDFAppToolGUIMeasure* gui = H::gui(shell);
    QVERIFY(gui && tab);
    QPointer<pdf::PDFAppMeasureOverlay> overlay = gui->getOverlay();
    QVERIFY(overlay);
    QPointer<pdf::PDFAppToolCallout> callout = overlay->getCallout();
    QVERIFY(callout && callout->isVisible());

    pdf::PDFWidget* widget = tab->getView()->getPdfWidget();
    pdf::PDFDrawWidgetProxy* proxy = widget->getDrawWidgetProxy();
    const pdf::IDrawWidgetInputInterface* input = overlay.data();
    const auto inputCount = [&]() { return std::count(widget->getInputInterfaces().cbegin(), widget->getInputInterfaces().cend(), input); };
    QCOMPARE(inputCount(), 1);

    // The draw interface is registered by its token (the set of the proxy is private)
    pdf::PDFAppCanvasDrawToken* drawTokenObject = nullptr;
    for (pdf::PDFLifetimeToken* token : overlay->findChildren<pdf::PDFLifetimeToken*>())
    {
        drawTokenObject = drawTokenObject ? drawTokenObject : dynamic_cast<pdf::PDFAppCanvasDrawToken*>(token);
    }
    QPointer<pdf::PDFLifetimeToken> drawToken = drawTokenObject;
    QVERIFY(drawToken && !drawToken->isReleased());
    QCOMPARE(drawTokenObject->getProxy(), proxy);
    QVERIFY(pdf::PDFDeferredDeletion::getConnectionCount(overlay.data()) >= 3);

    pdf::PDFDeferredDeletion::retire(overlay.data());

    // At once, before the event loop: the overlay is still alive (inert), deleted later
    QVERIFY(overlay);
    QCOMPARE(inputCount(), 0);
    QVERIFY(drawToken && drawToken->isReleased());
    QVERIFY(!drawTokenObject->getProxy());
    QCOMPARE(pdf::PDFDeferredDeletion::getConnectionCount(overlay.data()), 0);
    QVERIFY(callout && pdf::PDFDeferredDeletion::isRetired(callout.data()));
    QVERIFY(!callout->isVisible());

    AppToolShellFixture::settle();
    QVERIFY(!overlay);
    QVERIFY(!callout);
    QCOMPARE(inputCount(), 0);
}

void AppToolMeasureTest::retireToolClosesItsQuestion()
{
    // Step A: the question of askClose belongs to the GUI (setOwner); when the tool goes without an answer (the shell
    // is retired - a close of the tab, MCP), the question closes at once and unanswered: no Save and Close, no
    // Discard reaches the tool, nothing is written into the document
    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* tab = nullptr;
    QPointer<PDFDocumentToolShell> shell = H::openSimple(fixture, &tab);
    QPointer<PDFAppToolGUIMeasure> gui = H::gui(shell);
    QVERIFY(gui && tab);
    QVERIFY(gui->addMeasurement(0, PDFMeasureKind::Distance, { QPointF(100, 100), QPointF(172, 100) }, PDFAppMeasureDrawKind::Linear));
    AppToolShellFixture::settle();
    const size_t annotationCount = H::annotations(tab->getDocument()).size();

    QPointer<QDialog> question = gui->askClose();
    QVERIFY(question && question->isVisible());
    QCOMPARE(question->objectName(), QStringLiteral("toolCloseQuestion"));
    QCOMPARE(pdf::PDFDeferredDeletion::getOwner(question.data()), static_cast<QObject*>(gui.data()));
    QSignalSpy finished(question.data(), &QDialog::finished);

    pdf::PDFDeferredDeletion::retire(shell.data());

    QVERIFY(question);
    QVERIFY(pdf::PDFDeferredDeletion::isRetired(question.data()));
    QVERIFY(!question->isVisible());
    QCOMPARE(finished.count(), 0);

    AppToolShellFixture::settle();
    QVERIFY(!question);
    QVERIFY(!gui);
    QCOMPARE(H::annotations(tab->getDocument()).size(), annotationCount);
}

/// Helpers of the removal of the measurements
class MeasureRemovalTestHelper
{
public:
    MeasureRemovalTestHelper() = delete;

    static constexpr quint32 NO_ANNOTATIONS = 0xFFFFFFFCu & ~0x0020u;

    static QString ownerPassword() { return QStringLiteral("owner-secret"); }

    /// A document of one page A4 with \p count measurement annotations: horizontal lines of 200 points from (100,
    /// 700) down by 100. The annotation \p locked has the flag Locked (Table 167), the first one a reply (Table 172:
    /// /IRT); a certification of Table 257; without bit 6 of Table 22 with an owner password
    static QString write(const QString& filePath, int count, int locked = -1, int certification = 0, bool isRestricted = false)
    {
        pdf::PDFDocumentBuilder builder;
        const pdf::PDFObjectReference page = builder.appendPage(QRectF(0, 0, 595, 842));
        builder.ensureDocumentId();
        const pdf::PDFDocument plain = builder.build();
        std::vector<pdf::PDFMeasureItem> items;
        for (int i = 0; i < count; ++i)
        {
            pdf::PDFMeasureItem item;
            item.pageIndex = 0;
            item.kind = PDFMeasureKind::Distance;
            item.points = { QPointF(100, 700 - 100 * i), QPointF(300, 700 - 100 * i) };
            item.scale = PDFMeasureScale::createIdentity();
            items.push_back(item);
        }
        int added = 0;
        QString error;
        const std::optional<pdf::PDFDocument> measured = pdf::PDFDocumentToolMeasure::addAnnotations(&plain, items, pdf::PDFMeasureDisplayUnits(), pdf::PDFMeasureAnnotationStyle(), &added, nullptr, &error);
        if (!measured || added != count)
        {
            return QString();
        }

        pdf::PDFDocumentBuilder changed(&*measured);
        const std::vector<pdf::PDFMeasureAnnotationInfo> annotations = pdf::PDFMeasureAnnotationInfo::readPages(&*measured, { 0 }, 1000, 1000, nullptr, nullptr);
        for (size_t i = 0; i < annotations.size(); ++i)
        {
            if (int(i) == locked)
            {
                pdf::PDFObjectFactory update;
                update.beginDictionary();
                update.beginDictionaryItem("F");
                update << pdf::PDFInteger(pdf::PDFAnnotation::Print | pdf::PDFAnnotation::Locked);
                update.endDictionaryItem();
                update.endDictionary();
                changed.mergeTo(annotations[i].annotation, update.takeObject());
            }
        }
        if (!annotations.empty())
        {
            const pdf::PDFObjectReference reply = changed.createAnnotationText(page, QRectF(400, 100, 20, 20), pdf::TextAnnotationIcon::Comment, QStringLiteral("Replier"), QString(), QStringLiteral("Reply"), false);
            pdf::PDFObjectFactory update;
            update.beginDictionary();
            update.beginDictionaryItem("IRT");
            update << annotations[0].annotation;
            update.endDictionaryItem();
            update.endDictionary();
            changed.mergeTo(reply, update.takeObject());
        }
        if (certification > 0)
        {
            H::certify(changed, certification);
        }
        if (isRestricted)
        {
            pdf::PDFSecurityHandlerFactory::SecuritySettings settings;
            settings.algorithm = pdf::PDFSecurityHandlerFactory::AES_256;
            settings.ownerPassword = ownerPassword();
            settings.permissions = NO_ANNOTATIONS;
            pdf::PDFSecurityHandlerPointer handler = pdf::PDFSecurityHandlerFactory::createSecurityHandler(settings);
            bool isFirst = true;
            handler->authenticate([&isFirst](bool* ok) { *ok = isFirst; isFirst = false; return QString(); }, false);
            changed.setSecurityHandler(handler);
        }
        pdf::PDFDocument document = changed.build();
        return AppDocumentSamples::write(document, filePath) ? filePath : QString();
    }

    /// The tool over the document of write (the drawing mode as after the entry)
    static PDFAppToolGUIMeasure* open(AppToolShellFixture& fixture, pdf::PDFAppDocumentTab** tab, PDFDocumentToolShell** shell, int count, int locked = -1, int certification = 0, bool isRestricted = false)
    {
        *shell = H::open(fixture, write(fixture.path(QStringLiteral("Measured.pdf")), count, locked, certification, isRestricted), tab);
        PDFAppToolGUIMeasure* gui = H::gui(*shell);
        return gui && int(gui->getAnnotations().size()) == count ? gui : nullptr;
    }

    /// The number of the annotations of the page (the replies and the popups too)
    static int pageAnnotationCount(pdf::PDFAppDocument* document)
    {
        const pdf::PDFDocumentPointer pdf = document->getDocument();
        return int(pdf->getCatalog()->getPage(0)->getAnnotations().size());
    }

    /// The place of the × of the row (a null point = the row has none)
    static QPoint cross(const PDFAppToolGUIMeasure* gui, int row)
    {
        pdf::PDFListView* view = gui->getListView();
        const QModelIndex index = gui->getListModel()->index(row);
        QStyleOptionViewItem option;
        option.initFrom(view->viewport());
        option.rect = view->visualRect(index);
        const pdf::PDFRowDelegate* delegate = qobject_cast<const pdf::PDFRowDelegate*>(view->itemDelegate());
        for (const pdf::PDFRowDelegate::Action& action : delegate->getActions(option, index))
        {
            if (action.id == pdf::PDFAppMeasureListDelegate::RemoveAction)
            {
                return action.rect.center().toPoint();
            }
        }
        return QPoint();
    }

    static void clickCross(const PDFAppToolGUIMeasure* gui, int row)
    {
        QTest::mouseClick(gui->getListView()->viewport(), Qt::LeftButton, Qt::NoModifier, cross(gui, row));
        AppToolShellFixture::settle();
    }

    /// The heights of the lines of the annotations of the document from the top of the page
    static QList<int> heights(pdf::PDFAppDocument* document)
    {
        QList<int> result;
        for (const pdf::PDFMeasureAnnotationInfo& annotation : H::annotations(document))
        {
            result << qRound(annotation.points.front().y());
        }
        std::sort(result.begin(), result.end(), std::greater<int>());
        return result;
    }

    /// The name of the step, which Undo of the tool takes back
    static QString undoText(PDFDocumentToolShell* shell) { return shell->getUndoTarget()->getUndoText(); }
};

using R = MeasureRemovalTestHelper;

void AppToolMeasureTest::outlineOfShapesIsClosed_data()
{
    QTest::addColumn<int>("kind");
    QTest::addColumn<int>("close");     // 0 Enter, 1 a click on the first corner, 2 a click near it
    QTest::addColumn<bool>("isSelected");

    QTest::newRow("Area, Enter") << int(PDFAppMeasureDrawKind::Area) << 0 << false;
    QTest::newRow("Area, the first corner") << int(PDFAppMeasureDrawKind::Area) << 1 << false;
    QTest::newRow("Area, near the first corner") << int(PDFAppMeasureDrawKind::Area) << 2 << false;
    QTest::newRow("Area, selected") << int(PDFAppMeasureDrawKind::Area) << 0 << true;
    QTest::newRow("Rectangle Area") << int(PDFAppMeasureDrawKind::RectangleArea) << 0 << false;
    QTest::newRow("Rectangle Area, selected") << int(PDFAppMeasureDrawKind::RectangleArea) << 0 << true;
    QTest::newRow("Perimeter, Enter") << int(PDFAppMeasureDrawKind::Perimeter) << 0 << false;
    QTest::newRow("Perimeter, the first corner") << int(PDFAppMeasureDrawKind::Perimeter) << 1 << false;
    QTest::newRow("Rectangle Perimeter") << int(PDFAppMeasureDrawKind::RectanglePerimeter) << 0 << false;
}

void AppToolMeasureTest::outlineOfShapesIsClosed()
{
    // Owner 2026-12-24: "the measured area is not closed, the line between the last and the first point is missing".
    // Every edge of a finished shape is drawn - by both painters of the canvas (the raster one of Qt and Blend2D, the
    // default one, whose polygon was filled whole and outlined open), at 1x and 2x, and on the canvas itself.
    QFETCH(int, kind);
    QFETCH(int, close);
    QFETCH(bool, isSelected);
    const PDFAppMeasureDrawKind drawKind = PDFAppMeasureDrawKind(kind);
    const bool isRectangle = drawKind == PDFAppMeasureDrawKind::RectangleArea || drawKind == PDFAppMeasureDrawKind::RectanglePerimeter;

    MeasureShapeDrawing drawing;
    QVERIFY(drawing.open(0, 1.0, drawKind));

    // Five corners as in the picture of the owner, or two opposite ones of a rectangle
    QList<QPoint> corners;
    for (const QPoint& offset : { QPoint(-120, -90), QPoint(20, -110), QPoint(130, -20), QPoint(90, 110), QPoint(-70, 100) })
    {
        corners << drawing.canvas->rect().center() + offset;
    }
    if (isRectangle)
    {
        const QRect rect(corners[0], corners[3]);
        drawing.click(rect.topLeft());
        drawing.click(QPoint(rect.right(), rect.bottom()));
        corners = { rect.topLeft(), QPoint(rect.right(), rect.top()), QPoint(rect.right(), rect.bottom()), QPoint(rect.left(), rect.bottom()) };
    }
    else
    {
        for (const QPoint& corner : corners)
        {
            drawing.click(corner);
        }
        switch (close)
        {
            case 0:
                QTest::keyClick(drawing.canvas, Qt::Key_Return);
                break;
            case 1:
                drawing.click(corners[0]);
                break;
            default:
                drawing.click(corners[0] + QPoint(7, 6));
                break;
        }
    }
    AppToolShellFixture::settle();
    QCOMPARE(drawing.gui->getMeasurements().size(), size_t(1));
    drawing.gui->setDrawKind(PDFAppMeasureDrawKind::Linear);
    if (isSelected)
    {
        // The selection shows the page of the measurement: the corners move with it
        const QTransform before = drawing.matrix();
        drawing.gui->selectRow(0);
        AppToolShellFixture::settle();
        for (QPoint& corner : corners)
        {
            corner = (before.inverted() * drawing.matrix()).map(QPointF(corner)).toPoint();
            QVERIFY(drawing.canvas->rect().contains(corner));
        }
    }
    drawing.move(QPoint(1, 1));
    AppToolShellFixture::settle();

    // A dashed line of the perimeter has gaps: at least 40 % of the edge is drawn, a solid one whole
    const bool isDashed = drawKind == PDFAppMeasureDrawKind::Perimeter || drawKind == PDFAppMeasureDrawKind::RectanglePerimeter;
    auto getMissingEdge = [&corners, isDashed](const QImage& image, qreal ratio, bool isOverPage)
    {
        for (qsizetype i = 0; i < corners.size(); ++i)
        {
            const QLineF edge(corners[i], corners[(i + 1) % corners.size()]);
            int samples = 0;
            int drawn = 0;
            for (qreal t = 0.1; t <= 0.9; t += 0.01)
            {
                const QPointF point = edge.pointAt(t) * ratio;
                bool isDrawn = false;
                for (int y = -qCeil(ratio); y <= qCeil(ratio) && !isDrawn; ++y)
                {
                    for (int x = -qCeil(ratio); x <= qCeil(ratio) && !isDrawn; ++x)
                    {
                        const QPoint pixel(qRound(point.x()) + x, qRound(point.y()) + y);
                        const QRgb color = image.valid(pixel) ? image.pixel(pixel) : qRgba(255, 255, 255, 0);
                        isDrawn = isOverPage ? qGray(color) < 128 : qAlpha(color) > 128;
                    }
                }
                ++samples;
                drawn += isDrawn ? 1 : 0;
            }
            if (drawn < samples * (isDashed ? 0.4 : 0.97))
            {
                return QStringLiteral("the edge %1 -> %2 has %3 of %4 samples").arg(i + 1).arg((i + 1) % corners.size() + 1).arg(drawn).arg(samples);
            }
        }
        return QString();
    };

    for (const qreal ratio : { 1.0, 2.0 })
    {
        for (const bool isBlend2D : { false, true })
        {
            QImage image(drawing.canvas->size() * ratio, QImage::Format_ARGB32_Premultiplied);
            image.setDevicePixelRatio(ratio);
            image.fill(Qt::transparent);
            if (isBlend2D)
            {
                pdf::PDFBLPaintDevice device(image, false);
                QPainter painter;
                QVERIFY(painter.begin(&device));
                drawing.overlay->drawPostRendering(&painter, drawing.canvas->rect());
            }
            else
            {
                QPainter painter(&image);
                drawing.overlay->drawPostRendering(&painter, drawing.canvas->rect());
            }
            const QString missing = getMissingEdge(image, ratio, false);
            QVERIFY2(missing.isEmpty(), qPrintable(QStringLiteral("%1 at %2x: %3").arg(isBlend2D ? QStringLiteral("Blend2D") : QStringLiteral("QPainter")).arg(ratio).arg(missing)));
        }
    }

    // What the user sees
    const QImage canvasImage = drawing.canvas->grab().toImage();
    const QString missing = getMissingEdge(canvasImage, canvasImage.devicePixelRatio(), true);
    QVERIFY2(missing.isEmpty(), qPrintable(QStringLiteral("canvas: ") + missing));
}

void AppToolMeasureTest::clearAsksForMoreMeasurements()
{
    // The review of the manual, D7-3: Clear temporary measurements removes more measurements without Undo - it asks
    // first, as Clear All of Redact; one measurement goes at once
    AppToolShellFixture fixture;
    PDFDocumentToolShell* shell = H::openSimple(fixture);
    PDFAppToolGUIMeasure* gui = H::gui(shell);
    QVERIFY(gui);
    for (int i = 0; i < 3; ++i)
    {
        QVERIFY(gui->addMeasurement(0, PDFMeasureKind::Distance, { QPointF(100, 100 + 50 * i), QPointF(172, 100 + 50 * i) }, PDFAppMeasureDrawKind::Linear));
    }
    AppToolShellFixture::settle();

    auto findQuestion = [&fixture]()
    {
        pdf::PDFMessageBox* dialog = fixture.window->findChild<pdf::PDFMessageBox*>(QStringLiteral("measureClearDialog"));
        return dialog && dialog->isVisible() ? dialog : nullptr;
    };
    gui->getClearButton()->click();
    AppToolShellFixture::settle();
    QCOMPARE(gui->getMeasurements().size(), size_t(3));
    QPointer<pdf::PDFMessageBox> dialog = findQuestion();
    QVERIFY(dialog);
    QCOMPARE(dialog->accessibleName(), QStringLiteral("Remove all 3 temporary measurements?"));
    dialog->findChild<QPushButton*>(QStringLiteral("measureClearCancel"))->click();
    AppToolShellFixture::settle();
    QVERIFY(!dialog);
    QCOMPARE(gui->getMeasurements().size(), size_t(3));

    gui->getClearButton()->click();
    AppToolShellFixture::settle();
    dialog = findQuestion();
    QVERIFY(dialog);
    AppToolShellFixture::screenshotDialog(dialog, QStringLiteral("review-measure-clear-question"));
    dialog->findChild<QPushButton*>(QStringLiteral("measureClearRemove"))->click();
    AppToolShellFixture::settle();
    QVERIFY(!dialog);
    QVERIFY(gui->getMeasurements().empty());

    QVERIFY(gui->addMeasurement(0, PDFMeasureKind::Distance, { QPointF(100, 100), QPointF(172, 100) }, PDFAppMeasureDrawKind::Linear));
    AppToolShellFixture::settle();
    gui->getClearButton()->click();
    AppToolShellFixture::settle();
    QVERIFY(!findQuestion());
    QVERIFY(gui->getMeasurements().empty());
}

void AppToolMeasureTest::settingsAreRemembered()
{
    // The review of the manual, D7-2: the units and the labels are remembered as the last values of the other tools;
    // the scale belongs to its document (another document has the default scale)
    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* tab = nullptr;
    QPointer<PDFDocumentToolShell> shell = H::open(fixture, H::write(fixture.path(QStringLiteral("First.pdf")), false, 0), &tab);
    PDFAppToolGUIMeasure* gui = H::gui(shell);
    QVERIFY(gui);
    const QString defaultRatio = gui->getScaleRatioLabel()->text();
    const QString lengthUnit = QString::fromLatin1(pdf::PDFDocumentToolMeasure::PARAMETER_LENGTH_UNIT);
    const QString fontSize = QString::fromLatin1(pdf::PDFDocumentToolMeasure::PARAMETER_FONT_SIZE);
    const QString kind = QString::fromLatin1(pdf::PDFDocumentToolMeasure::PARAMETER_KIND);
    QVERIFY(shell->getModel()->setValue(lengthUnit, QStringLiteral("mm")).isEmpty());
    QVERIFY(shell->getModel()->setValue(fontSize, 14.0).isEmpty());
    gui->setDrawKind(PDFAppMeasureDrawKind::Area);
    gui->setScale(H::metric100());
    AppToolShellFixture::settle();
    QVERIFY(gui->getScaleRatioLabel()->text() != defaultRatio);
    shell->cancel();
    QVERIFY(AppToolShellFixture::waitFor([&shell]() { return !shell || shell->getState() == PDFDocumentToolShell::State::Closed; }));
    AppToolShellFixture::settle();

    PDFDocumentToolShell* second = H::open(fixture, H::write(fixture.path(QStringLiteral("Second.pdf")), false, 0), &tab);
    PDFAppToolGUIMeasure* secondGui = H::gui(second);
    QVERIFY(secondGui);
    QCOMPARE(second->getModel()->getValue(lengthUnit).toString(), QStringLiteral("mm"));
    QCOMPARE(second->getModel()->getValue(fontSize).toDouble(), 14.0);
    QCOMPARE(second->getModel()->getValue(kind).toString(), QString::fromLatin1(pdf::PDFDocumentToolMeasure::DRAW_AREA));
    QCOMPARE(secondGui->getScaleRatioLabel()->text(), defaultRatio);
}

void AppToolMeasureTest::annotationRemovedByCross()
{
    // Owner 2026-12-24: a measurement stored as an annotation has the × of the temporary ones. It removes the
    // annotation with its replies in one named step of Undo and asks nothing; the next row is selected
    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* tab = nullptr;
    PDFDocumentToolShell* shell = nullptr;
    PDFAppToolGUIMeasure* gui = R::open(fixture, &tab, &shell, 3);
    QVERIFY(gui);
    pdf::PDFAppDocument* document = tab->getDocument();
    QCOMPARE(R::heights(document), QList<int>({ 700, 600, 500 }));

    // Three measurements, the reply of the first one and the popup of the reply
    QCOMPARE(R::pageAnnotationCount(document), 5);
    QCOMPARE(gui->getLeftHeader()->getSubtitleLabel()->text(), QStringLiteral("0 temporary · 3 stored as annotations"));

    const int undoBefore = AppToolShellFixture::undoCount(document);
    QVERIFY(!R::cross(gui, 0).isNull());
    QCOMPARE(gui->getListModel()->index(0).data(pdf::PDFComponentRoles::StateIconRole).toString(), QStringLiteral("x"));
    fixture.screenshot(QStringLiteral("review-measure-annotation-rows"));
    R::clickCross(gui, 0);
    QVERIFY(H::waitRead(gui));
    QCOMPARE(R::heights(document), QList<int>({ 600, 500 }));
    QCOMPARE(R::pageAnnotationCount(document), 2);
    QCOMPARE(AppToolShellFixture::undoCount(document), undoBefore + 1);
    QCOMPARE(gui->getListModel()->rowCount(), 2);
    QCOMPARE(gui->getSelectedRow(), 0);
    QCOMPARE(gui->getLeftHeader()->getSubtitleLabel()->text(), QStringLiteral("0 temporary · 2 stored as annotations"));
    QCOMPARE(R::undoText(shell), QStringLiteral("Remove a measurement annotation"));

    // Undo brings it back with its reply, Redo removes it again; the selection points to an annotation of the list
    shell->getUndoTarget()->undo();
    AppToolShellFixture::settle();
    QVERIFY(H::waitRead(gui));
    QCOMPARE(R::heights(document), QList<int>({ 700, 600, 500 }));
    QCOMPARE(R::pageAnnotationCount(document), 5);
    QCOMPARE(gui->getListModel()->rowCount(), 3);
    QCOMPARE(gui->getSelectedRow(), 1);
    gui->selectRow(0);
    AppToolShellFixture::settle();
    shell->getUndoTarget()->redo();
    AppToolShellFixture::settle();
    QVERIFY(H::waitRead(gui));
    QCOMPARE(gui->getListModel()->rowCount(), 2);
    QCOMPARE(gui->getSelectedRow(), -1);
    for (const pdf::PDFAppMeasureShape& shape : gui->getOverlay()->getShapes())
    {
        QVERIFY(!shape.isSelected);
    }

    // The trash stays the one of the temporary measurements
    QVERIFY(!gui->getClearButton()->isEnabled());
}

void AppToolMeasureTest::deleteKeyInTheList()
{
    // Owner 2026-12-24: Delete removes the selected measurement of the list, an annotation or a temporary one; the
    // next row is selected, so Delete can be pressed again
    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* tab = nullptr;
    PDFDocumentToolShell* shell = nullptr;
    PDFAppToolGUIMeasure* gui = R::open(fixture, &tab, &shell, 3);
    QVERIFY(gui);
    pdf::PDFAppDocument* document = tab->getDocument();
    QVERIFY(gui->addMeasurement(0, PDFMeasureKind::Distance, { QPointF(100, 100), QPointF(172, 100) }, PDFAppMeasureDrawKind::Linear));
    QVERIFY(gui->addMeasurement(0, PDFMeasureKind::Distance, { QPointF(100, 200), QPointF(172, 200) }, PDFAppMeasureDrawKind::Linear));
    AppToolShellFixture::settle();
    QCOMPARE(gui->getListModel()->rowCount(), 5);

    pdf::PDFListView* view = gui->getListView();
    fixture.window->activateWindow();
    view->setFocus();
    view->setCurrentIndex(view->model()->index(1, 0));
    AppToolShellFixture::settle();
    QCOMPARE(gui->getSelectedRow(), 1);

    QTest::keyClick(view, Qt::Key_Delete);
    AppToolShellFixture::settle();
    QVERIFY(H::waitRead(gui));
    QCOMPARE(R::heights(document), QList<int>({ 700, 500 }));
    QCOMPARE(gui->getSelectedRow(), 1);
    QTest::keyClick(view, Qt::Key_Delete);
    AppToolShellFixture::settle();
    QVERIFY(H::waitRead(gui));
    QCOMPARE(R::heights(document), QList<int>({ 700 }));

    // The temporary measurements are the next ones; after the last row the row before it is selected
    QCOMPARE(gui->getSelectedRow(), 1);
    QTest::keyClick(view, Qt::Key_Delete);
    AppToolShellFixture::settle();
    QCOMPARE(gui->getMeasurements().size(), size_t(1));
    QCOMPARE(gui->getSelectedRow(), 1);
    QTest::keyClick(view, Qt::Key_Delete);
    AppToolShellFixture::settle();
    QVERIFY(gui->getMeasurements().empty());
    QCOMPARE(gui->getSelectedRow(), 0);
    QTest::keyClick(view, Qt::Key_Delete);
    AppToolShellFixture::settle();
    QVERIFY(H::waitRead(gui));
    QVERIFY(H::annotations(document).empty());
    QCOMPARE(gui->getSelectedRow(), -1);
    QVERIFY(gui->getEmptyCard()->isVisible());
}

void AppToolMeasureTest::deleteKeyOnThePage()
{
    // Owner 2026-12-24: Delete works with the focus on the page too, but not while a shape is being drawn
    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* tab = nullptr;
    PDFDocumentToolShell* shell = nullptr;
    PDFAppToolGUIMeasure* gui = R::open(fixture, &tab, &shell, 3);
    QVERIFY(gui);
    pdf::PDFAppDocument* document = tab->getDocument();
    QWidget* canvas = H::focusCanvas(tab);
    QVERIFY(canvas);

    // Nothing selected: nothing removed
    QTest::keyClick(canvas, Qt::Key_Delete);
    AppToolShellFixture::settle();
    QCOMPARE(H::annotations(document).size(), size_t(3));

    gui->selectRow(1);
    AppToolShellFixture::settle();
    canvas->setFocus();
    gui->getOverlay()->addPoint(0, QPointF(400, 300));
    QTest::keyClick(canvas, Qt::Key_Delete);
    AppToolShellFixture::settle();
    QCOMPARE(H::annotations(document).size(), size_t(3));
    QCOMPARE(gui->getOverlay()->getPoints().size(), size_t(1));
    gui->getOverlay()->restart();

    QTest::keyClick(canvas, Qt::Key_Delete);
    AppToolShellFixture::settle();
    QVERIFY(H::waitRead(gui));
    QCOMPARE(R::heights(document), QList<int>({ 700, 500 }));
    QCOMPARE(gui->getSelectedRow(), 1);
    QTest::keyClick(canvas, Qt::Key_Delete);
    AppToolShellFixture::settle();
    QVERIFY(H::waitRead(gui));
    QCOMPARE(R::heights(document), QList<int>({ 700 }));

    // A temporary measurement as well
    QVERIFY(gui->addMeasurement(0, PDFMeasureKind::Distance, { QPointF(100, 100), QPointF(172, 100) }, PDFAppMeasureDrawKind::Linear));
    AppToolShellFixture::settle();
    gui->selectRow(1);
    AppToolShellFixture::settle();
    canvas->setFocus();
    QTest::keyClick(canvas, Qt::Key_Delete);
    AppToolShellFixture::settle();
    QVERIFY(gui->getMeasurements().empty());
    QCOMPARE(R::heights(document), QList<int>({ 700 }));
}

void AppToolMeasureTest::deleteKeyOfTextField()
{
    // Owner 2026-12-24: in a text field Delete deletes a character, never the selected measurement
    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* tab = nullptr;
    PDFDocumentToolShell* shell = nullptr;
    PDFAppToolGUIMeasure* gui = R::open(fixture, &tab, &shell, 2);
    QVERIFY(gui);
    gui->selectRow(0);
    AppToolShellFixture::settle();
    QCOMPARE(gui->getSelectedRow(), 0);

    QWidget* labels = fixture.window->findChild<QWidget*>(QStringLiteral("measureLabelsCard"));
    QVERIFY(labels);
    QDoubleSpinBox* size = labels->findChild<QDoubleSpinBox*>();
    QVERIFY(size);
    QLineEdit* field = size->findChild<QLineEdit*>();
    QVERIFY(field);
    fixture.window->activateWindow();
    size->setFocus();
    field->setCursorPosition(0);
    const QString text = field->text();
    QTest::keyClick(QApplication::focusWidget(), Qt::Key_Delete);
    AppToolShellFixture::settle();
    QVERIFY(field->text().size() < text.size());
    QCOMPARE(H::annotations(tab->getDocument()).size(), size_t(2));
    QCOMPARE(gui->getListModel()->rowCount(), 2);
    QCOMPARE(gui->getSelectedRow(), 0);

    // The selected measurement goes only by Delete of the list
    gui->getListView()->setFocus();
    QTest::keyClick(gui->getListView(), Qt::Key_Delete);
    AppToolShellFixture::settle();
    QCOMPARE(H::annotations(tab->getDocument()).size(), size_t(1));
}

void AppToolMeasureTest::clickOnPageSelectsRow()
{
    // Owner 2026-12-24: when nothing is drawn (after Esc), a click on a measurement on the page selects its row - an
    // annotation by its line, a temporary area also by its inside; the page does not move
    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* tab = nullptr;
    PDFDocumentToolShell* shell = nullptr;
    PDFAppToolGUIMeasure* gui = R::open(fixture, &tab, &shell, 2);
    QVERIFY(gui);
    QVERIFY(gui->addMeasurement(0, PDFMeasureKind::Area, { QPointF(100, 400), QPointF(300, 400), QPointF(300, 500), QPointF(100, 500) }, PDFAppMeasureDrawKind::Area));
    AppToolShellFixture::settle();
    QCOMPARE(gui->getListModel()->rowCount(), 3);
    QWidget* canvas = H::focusCanvas(tab);
    QVERIFY(canvas);
    auto place = [tab](const QPointF& point)
    {
        bool ok = false;
        const QPoint position = AppToolShellFixture::pageToWidget(tab->getView(), 0, point, &ok);
        return ok ? position : QPoint(-1, -1);
    };

    // Drawing: a click is a point
    QTest::mouseClick(canvas, Qt::LeftButton, Qt::NoModifier, place(QPointF(200, 600)));
    AppToolShellFixture::settle();
    QCOMPARE(gui->getSelectedRow(), -1);
    QCOMPARE(gui->getOverlay()->getPoints().size(), size_t(1));
    QTest::keyClick(canvas, Qt::Key_Escape);
    AppToolShellFixture::settle();
    QTest::keyClick(canvas, Qt::Key_Escape);
    AppToolShellFixture::settle();
    QVERIFY(!gui->getOverlay()->getInput());

    const QPoint before = place(QPointF(200, 600));
    QTest::mouseClick(canvas, Qt::LeftButton, Qt::NoModifier, before + QPoint(0, 2));
    AppToolShellFixture::settle();
    QCOMPARE(gui->getSelectedRow(), 1);
    QCOMPARE(gui->getListView()->currentIndex().row(), 1);
    QCOMPARE(place(QPointF(200, 600)), before);
    QTest::mouseClick(canvas, Qt::LeftButton, Qt::NoModifier, place(QPointF(150, 430)));
    AppToolShellFixture::settle();
    QCOMPARE(gui->getSelectedRow(), 2);
    QVERIFY(gui->getOverlay()->getShapes().front().isSelected);

    // Delete right after the click
    QTest::keyClick(canvas, Qt::Key_Delete);
    AppToolShellFixture::settle();
    QVERIFY(gui->getMeasurements().empty());
    QCOMPARE(gui->getSelectedRow(), 1);
}

void AppToolMeasureTest::removalRefused()
{
    // Owner 2026-12-24: where the document forbids it, a row has no × and says why; Delete removes nothing
    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* tab = nullptr;
    PDFDocumentToolShell* shell = nullptr;
    PDFAppToolGUIMeasure* gui = R::open(fixture, &tab, &shell, 2, 1);
    QVERIFY(gui);
    pdf::PDFAppDocument* document = tab->getDocument();
    auto toolTip = [](const PDFAppToolGUIMeasure* measure, int row) { return measure->getListModel()->index(row).data(Qt::ToolTipRole).toString(); };

    // One locked annotation (Table 167, bit 8), the other one can go
    QVERIFY(!R::cross(gui, 0).isNull());
    QVERIFY(R::cross(gui, 1).isNull());
    QVERIFY(gui->getListModel()->index(1).data(pdf::PDFComponentRoles::StateIconRole).toString().isEmpty());
    QVERIFY2(toolTip(gui, 1).contains(QStringLiteral("The annotation is locked.")), qPrintable(toolTip(gui, 1)));
    QVERIFY(!toolTip(gui, 0).contains(QStringLiteral("locked")));
    gui->selectRow(1);
    AppToolShellFixture::settle();
    QWidget* canvas = H::focusCanvas(tab);
    QVERIFY(canvas);
    QTest::keyClick(canvas, Qt::Key_Delete);
    gui->getListView()->setFocus();
    QTest::keyClick(gui->getListView(), Qt::Key_Delete);
    AppToolShellFixture::settle();
    QCOMPARE(H::annotations(document).size(), size_t(2));

    // The locked document: no row of an annotation can go, a temporary one can
    QVERIFY(gui->addMeasurement(0, PDFMeasureKind::Distance, { QPointF(100, 100), QPointF(172, 100) }, PDFAppMeasureDrawKind::Linear));
    document->setLocked(true);
    AppToolShellFixture::settle();
    QVERIFY(R::cross(gui, 0).isNull());
    QVERIFY2(toolTip(gui, 0).contains(QStringLiteral("Document is locked")), qPrintable(toolTip(gui, 0)));
    QVERIFY(!R::cross(gui, 2).isNull());
    gui->selectRow(0);
    canvas->setFocus();
    QTest::keyClick(canvas, Qt::Key_Delete);
    AppToolShellFixture::settle();
    QCOMPARE(H::annotations(document).size(), size_t(2));
    document->setLocked(false);
    AppToolShellFixture::settle();
    QVERIFY(!R::cross(gui, 0).isNull());

    // Table 257: a certification of P = 2 allows no change of the annotations
    AppToolShellFixture certified;
    pdf::PDFAppDocumentTab* certifiedTab = nullptr;
    PDFDocumentToolShell* certifiedShell = nullptr;
    PDFAppToolGUIMeasure* certifiedGui = R::open(certified, &certifiedTab, &certifiedShell, 2, -1, 2);
    QVERIFY(certifiedGui);
    QVERIFY(R::cross(certifiedGui, 0).isNull());
    QVERIFY2(toolTip(certifiedGui, 0).contains(QStringLiteral("The certification of this document does not allow changes of annotations.")), qPrintable(toolTip(certifiedGui, 0)));
}

void AppToolMeasureTest::removalAsksOwnerPassword()
{
    // Owner 2026-12-24: a missing permission (bit 6 of Table 22) asks for the owner password as the other changes of
    // annotations; after the unlock the same × removes the annotation
    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* tab = nullptr;
    PDFDocumentToolShell* shell = nullptr;
    PDFAppToolGUIMeasure* gui = R::open(fixture, &tab, &shell, 2, -1, 0, true);
    QVERIFY(gui);
    pdf::PDFAppDocument* document = tab->getDocument();
    QVERIFY(!gui->canWriteAnnotations());
    QVERIFY(!R::cross(gui, 0).isNull());
    R::clickCross(gui, 0);
    QCOMPARE(H::annotations(document).size(), size_t(2));
    pdf::PDFAppPasswordDialog* dialog = nullptr;
    for (pdf::PDFAppPasswordDialog* candidate : fixture.window->findChildren<pdf::PDFAppPasswordDialog*>())
    {
        dialog = candidate->isVisible() ? candidate : dialog;
    }
    QVERIFY(dialog && dialog->isDocumentMode());
    QTest::keyClicks(dialog->getPasswordField(), R::ownerPassword());
    QTest::mouseClick(dialog->getUnlockButton(), Qt::LeftButton);
    AppToolShellFixture::settle();
    QVERIFY(H::waitRead(gui));
    QVERIFY(gui->canWriteAnnotations());
    R::clickCross(gui, 0);
    QVERIFY(H::waitRead(gui));
    QCOMPARE(R::heights(document), QList<int>({ 600 }));
}

void AppToolMeasureTest::onlySelectedMeasurementIsMarked()
{
    // The picture of the owner (2026-12-24): one row was selected, another measurement on the page had a blue frame
    // too. The view frames the annotation selected before the tool and the one under the cursor: while Measure is
    // open, only its selected measurement is marked; the view selects again after the tool
    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* tab = fixture.open(R::write(fixture.path(QStringLiteral("Measured.pdf")), 2));
    QVERIFY(tab && AppToolShellFixture::waitFor([tab]() { return tab->getDocument() && tab->getDocument()->isReady(); }));
    AppToolShellFixture::settle();
    const std::vector<pdf::PDFMeasureAnnotationInfo> annotations = H::annotations(tab->getDocument());
    QCOMPARE(annotations.size(), size_t(2));
    pdf::PDFAppAnnotationController* controller = tab->getView()->getAnnotationController();
    controller->selectAnnotations({ annotations[1].annotation });
    AppToolShellFixture::settle();
    QVERIFY(controller->hasAnnotationSelection());

    QPointer<PDFDocumentToolShell> shell = fixture.openTool(tab, H::toolId());
    PDFAppToolGUIMeasure* gui = H::gui(shell);
    QVERIFY(gui && H::waitRead(gui));
    QVERIFY(!controller->hasAnnotationSelection());
    QWidget* canvas = H::focusCanvas(tab);
    QVERIFY(canvas);
    QTest::keyClick(canvas, Qt::Key_Escape);
    AppToolShellFixture::settle();
    QVERIFY(!gui->getOverlay()->getInput());
    gui->selectRow(0);
    AppToolShellFixture::settle();

    // The cursor over the other measurement draws nothing around it
    bool ok = false;
    const QPoint other = AppToolShellFixture::pageToWidget(tab->getView(), 0, QPointF(200, 600), &ok);
    QVERIFY(ok);
    auto moveTo = [canvas](const QPoint& position)
    {
        QMouseEvent move(QEvent::MouseMove, position, canvas->mapToGlobal(position), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
        QCoreApplication::sendEvent(canvas, &move);
        AppToolShellFixture::settle();
    };
    moveTo(QPoint(2, 2));
    const QImage before = canvas->grab().toImage();
    moveTo(other);
    QVERIFY(canvas->grab().toImage() == before);

    // Nor does a click, which selects its row
    QTest::mouseClick(canvas, Qt::LeftButton, Qt::NoModifier, other);
    AppToolShellFixture::settle();
    QCOMPARE(gui->getSelectedRow(), 1);
    QVERIFY(!controller->hasAnnotationSelection());
    int selected = 0;
    for (const pdf::PDFAppMeasureShape& shape : gui->getOverlay()->getShapes())
    {
        selected += shape.isSelected ? 1 : 0;
    }
    QCOMPARE(selected, 1);

    shell->cancel();
    QVERIFY(AppToolShellFixture::waitFor([&shell]() { return !shell || shell->getState() == PDFDocumentToolShell::State::Closed; }));
    AppToolShellFixture::settle();
    controller->selectAnnotations({ annotations[0].annotation });
    AppToolShellFixture::settle();
    QVERIFY(controller->hasAnnotationSelection());
}

void AppToolMeasureTest::calloutTitlesAreWhole()
{
    // The review of the manual, D7-6, and the picture of the owner: no title of a callout of the panel is cut
    // ("The scale cannot be remembered for this document", "Measurements go straight into the document")
    AppToolShellFixture fixture(QSize(1440, 960));
    PDFDocumentToolShell* shell = H::openSimple(fixture);
    PDFAppToolGUIMeasure* gui = H::gui(shell);
    QVERIFY(gui);
    auto check = [&](PDFAppToolGUIMeasure::Callout callout, const QString& text, const QString& screenshot)
    {
        AppToolShellFixture::settle();
        if (gui->getShownCallout() != std::optional<PDFAppToolGUIMeasure::Callout>(callout))
        {
            return QStringLiteral("another callout is shown");
        }
        const pdf::PDFLabel* title = gui->getCallout(callout)->getTitleLabel();
        fixture.screenshot(screenshot);
        if (title->text() != text)
        {
            return title->text();
        }
        const QFontMetrics metrics(title->font());
        const QRect needed = metrics.boundingRect(QRect(0, 0, title->width(), 10000), title->wordWrap() ? int(Qt::TextWordWrap) : 0, text);
        const int lines = qMax(1, qRound(qreal(needed.height()) / metrics.lineSpacing()));
        if (needed.width() > title->width() || title->height() < lines * metrics.ascent())
        {
            return QStringLiteral("cut: needs %1 x %2, has %3 x %4").arg(needed.width()).arg(needed.height()).arg(title->width()).arg(title->height());
        }
        return QString();
    };
    QCOMPARE(check(PDFAppToolGUIMeasure::Callout::NotRemembered, QStringLiteral("The scale cannot be remembered for this document"), QStringLiteral("review-measure-callout-not-remembered")), QString());
    shell->getModel()->setValue(QString::fromLatin1(pdf::PDFDocumentToolMeasure::PARAMETER_REMEMBER_SCALE), false);
    shell->getModel()->setValue(QString::fromLatin1(pdf::PDFDocumentToolMeasure::PARAMETER_STORAGE), QString::fromLatin1(pdf::PDFDocumentToolMeasure::STORAGE_ANNOTATIONS));
    QCOMPARE(check(PDFAppToolGUIMeasure::Callout::Annotations, QStringLiteral("Measurements go straight into the document"), QStringLiteral("review-measure-callout-annotations")), QString());
}

void AppToolMeasureTest::scaleTilesAreWhole()
{
    // The review of the manual, D7-6: the tile of a large scale of the menu Scale was "1:1,…" - the tile holds its text
    // whole or shows the icon of the scale (the title and the description say the scale)
    AppToolShellFixture fixture;
    PDFDocumentToolShell* shell = H::openSimple(fixture);
    PDFAppToolGUIMeasure* gui = H::gui(shell);
    QVERIFY(gui);
    const QFontMetricsF metrics(pdf::PDFThemeFonts::getFont(pdf::PDFThemeFonts::Role::CaptionSemiBold));
    int textCount = 0;
    int iconCount = 0;
    for (const QPointer<pdf::PDFTileRow>& row : gui->getScalePanel()->getRows())
    {
        if (!row->objectName().startsWith(QStringLiteral("measureScalePreset-")))
        {
            continue;
        }
        const QString text = row->getTileText();
        QVERIFY2(metrics.horizontalAdvance(text) <= 30.0, qPrintable(text));
        QVERIFY(!text.isEmpty() || !row->getIconName().isEmpty());
        textCount += text.isEmpty() ? 0 : 1;
        iconCount += text.isEmpty() ? 1 : 0;
    }
    QVERIFY(textCount >= 5);
    QVERIFY(iconCount >= 2);
}

void AppToolMeasureTest::listedKeys()
{
    // The keys of the manual (tool-review-measure.md, Keyboard and mouse) are listed with their state, and each of them
    // does what its title says
    using K = pdftest::ToolKeysTester;
    const QString toolGroup = QStringLiteral("In the tool");
    const QString pageGroup = QStringLiteral("On the page");
    const QString listGroup = QStringLiteral("In the list of the measurements");
    MeasureShapeDrawing drawing;
    QVERIFY(drawing.open(0, 1.0, PDFAppMeasureDrawKind::Perimeter));
    const auto rows = [&drawing](const QString& group) { return K::getRows(drawing.shell->getKeyGroups(), group); };

    // The drawing is on, nothing is drawn: Esc ends the drawing, it does not close the tool
    QCOMPARE(rows(toolGroup), QStringList({ "Save as Annotations | Ctrl+Enter | No temporary measurement", "One step back | Esc" }));
    QCOMPARE(rows(pageGroup), QStringList({ "Close the shape | Enter | Click at least 3 corners", "Show or hide the large cross | C", "Remove the selected measurement | Del | Select a measurement first" }));
    QCOMPARE(rows(listGroup), QStringList({ "Remove the measurement | Del | Nothing measured yet" }));

    // A distance has no shape to close; without a drawing there is no cross and Esc leaves the tool
    drawing.gui->setDrawKind(PDFAppMeasureDrawKind::Linear);
    QCOMPARE(rows(pageGroup).front(), QStringLiteral("Close the shape | Enter | Choose Perimeter or Area first"));
    QVERIFY(K::focus(drawing.canvas));
    QTest::keyClick(drawing.canvas, Qt::Key_Escape);
    AppToolShellFixture::settle();
    QCOMPARE(rows(pageGroup)[1], QStringLiteral("Show or hide the large cross | C | Choose what to measure first"));
    QCOMPARE(rows(toolGroup)[1], QStringLiteral("Close the tool | Esc"));

    // Three corners: the shape can be closed, a selected measurement is not removed from the page meanwhile
    drawing.gui->setDrawKind(PDFAppMeasureDrawKind::Perimeter);
    const auto drawCorners = [&drawing]()
    {
        drawing.click(drawing.first());
        drawing.click(drawing.second());
        drawing.click(drawing.third());
    };
    drawCorners();
    QCOMPARE(rows(pageGroup), QStringList({ "Close the shape | Enter", "Show or hide the large cross | C", "Remove the selected measurement | Del | Finish the drawing first" }));

    const auto count = [&drawing]() { return drawing.gui->getMeasurements().size(); };
    std::map<QString, K::Check> checks;
    checks[QStringLiteral("Close the shape")] = [&](const QKeySequence& sequence)
    {
        const size_t before = count();
        if (drawing.overlay->getPoints().empty())
        {
            drawCorners();
        }
        K::press(drawing.canvas, sequence);
        AppToolShellFixture::settle();
        QCOMPARE(count(), before + 1);
    };
    checks[QStringLiteral("Show or hide the large cross")] = [&](const QKeySequence& sequence)
    {
        const bool isShown = drawing.overlay->isCrossShown();
        K::press(drawing.canvas, sequence);
        QCOMPARE(drawing.overlay->isCrossShown(), !isShown);
        K::press(drawing.canvas, sequence);
        QCOMPARE(drawing.overlay->isCrossShown(), isShown);
    };
    checks[QStringLiteral("Remove the selected measurement")] = [&](const QKeySequence& sequence)
    {
        const size_t before = count();
        drawing.gui->selectRow(0);
        AppToolShellFixture::settle();
        QCOMPARE(rows(pageGroup).back(), QStringLiteral("Remove the selected measurement | Del"));
        QVERIFY(K::focus(drawing.canvas));
        K::press(drawing.canvas, sequence);
        AppToolShellFixture::settle();
        QCOMPARE(count(), before - 1);
    };
    checks[QStringLiteral("Remove the measurement")] = [&](const QKeySequence& sequence)
    {
        const size_t before = count();
        QCOMPARE(rows(listGroup), QStringList({ "Remove the measurement | Del" }));
        pdf::PDFListView* view = drawing.gui->getListView();
        QVERIFY(K::focus(view));
        view->setCurrentIndex(view->model()->index(0, 0));
        AppToolShellFixture::settle();
        K::press(view, sequence);
        AppToolShellFixture::settle();
        QCOMPARE(count(), before - 1);
    };
    const QString error = K::run(K::withoutShellKeys(drawing.shell->getKeyGroups()), checks);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(count(), size_t(0));
}

QTEST_MAIN(AppToolMeasureTest)

#include "tst_apptoolmeasuretest.moc"
