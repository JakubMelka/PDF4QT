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

// Add Page Numbers in the application (GUI_overhaul/page_numbers/plan.md, the frames edit-page-numbers*): the menus of the
// toolbar, the panel of the position, the box on the canvas (two clicks, the drag, the keys), the panels, the states and a
// run. The expected values are the texts of the frames and the geometry by hand: A4 is 210 x 297 mm = 595.2756 x 841.8898
// pt, the box of a preset 200 x 24 pt, 12 mm from the edges it touches (the contract of PDFDocumentToolPageNumbers), a
// millimeter 72 / 25.4 points; a mouse position of the stage is a point of the page by the matrix of the stage.

#include "apptoolshellfixture.h"
#include "contenttestdocuments.h"
#include "toolpagekeystester.h"
#include "contenttestfonts.h"

#include "pdfappannotatepanels.h"
#include "pdfappdocument.h"
#include "pdfappdocumenttab.h"
#include "pdfappdocumenttoolbar.h"
#include "pdfappdocumentview.h"
#include "pdfappmainwindow.h"
#include "pdfapppagenumberoverlay.h"
#include "pdfapptoolgui_pagenumbers.h"
#include "pdfapptoolpageregistry.h"
#include "pdfapptoolpagestage.h"
#include "pdfapptoolparametermodel.h"
#include "pdfapptoolresultdialog.h"
#include "pdfapptooltoolbar.h"
#include "pdftoolstartpage.h"

#include "pdfcatalog.h"
#include "pdfcms.h"
#include "pdfcontentcommands_text.h"
#include "pdfcontenteditsession.h"
#include "pdfcontenttext.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumenttool_pagenumbers.h"
#include "pdfdocumenttoolguiregistry.h"
#include "pdfdocumenttoolregistry.h"
#include "pdfwidgetstyle.h"

#include <QAction>
#include <QCheckBox>
#include <QGuiApplication>
#include <QLabel>
#include <QRawFont>
#include <QSignalSpy>
#include <QStyleHints>
#include <QTranslator>
#include <QtTest>

#include <algorithm>
#include <cmath>
#include <set>

using namespace pdftest;
using pdf::PDFDocumentToolShell;
using Tool = pdf::PDFDocumentToolPageNumbers;
using GUI = pdf::PDFAppPageNumbersToolGUI;
using Overlay = pdf::PDFAppPageNumberOverlay;

/// A translation of the presets of the GUI: "Page @ of #" of the tool GUI is "Seite @ von #" (every other text stays)
class PageNumbersTestTranslator : public QTranslator
{
public:
    virtual bool isEmpty() const override { return false; }

    virtual QString translate(const char* context, const char* sourceText, const char* disambiguation, int n) const override
    {
        Q_UNUSED(disambiguation);
        Q_UNUSED(n);
        if (qstrcmp(context, "pdf::PDFAppPageNumbersToolGUI") == 0 && qstrcmp(sourceText, "Page @ of #") == 0)
        {
            return QStringLiteral("Seite @ von #");
        }
        return QString();
    }
};

/// Helpers of the test
class PageNumbersGuiHelper
{
public:
    PageNumbersGuiHelper() = delete;

    static inline const QString TOOL_ID = QStringLiteral("edit.page-numbers");

    /// A4 in points
    static constexpr double A4_WIDTH = 595.2756;
    static constexpr double A4_HEIGHT = 841.8898;

    static double mm(double millimeters) { return millimeters * 72.0 / 25.4; }
    static double toMM(double points) { return points * 25.4 / 72.0; }

    /// A document of \p count A4 pages
    static QString writePages(const QString& filePath, int count)
    {
        pdf::PDFDocumentBuilder builder;
        for (int i = 0; i < count; ++i)
        {
            builder.appendPage(QRectF(0, 0, A4_WIDTH, A4_HEIGHT));
        }
        pdf::PDFDocument document = builder.build();
        return AppDocumentSamples::write(document, filePath) ? filePath : QString();
    }

    static pdf::PDFAppDocumentTab* openReady(AppToolShellFixture& fixture, const QString& filePath)
    {
        pdf::PDFAppDocumentTab* tab = fixture.open(filePath);
        if (!tab || !AppToolShellFixture::waitFor([tab]() { return tab->getDocument() && tab->getDocument()->isReady(); }))
        {
            return nullptr;
        }
        AppToolShellFixture::settle();
        return tab;
    }

    /// The tool on a document of \p count A4 pages (Report.pdf)
    static PDFDocumentToolShell* open(AppToolShellFixture& fixture, int count, pdf::PDFAppDocumentTab** tabResult = nullptr)
    {
        pdf::PDFAppDocumentTab* tab = openReady(fixture, writePages(fixture.path(QStringLiteral("Report.pdf")), count));
        if (!tab)
        {
            return nullptr;
        }
        if (tabResult)
        {
            *tabResult = tab;
        }
        PDFDocumentToolShell* shell = fixture.openTool(tab, TOOL_ID);
        AppToolShellFixture::settle();
        return shell;
    }

    static GUI* gui(PDFDocumentToolShell* shell)
    {
        return shell ? qobject_cast<GUI*>(shell->getGUI()) : nullptr;
    }

    static QStringList values(const pdf::PDFKeyValueList* list)
    {
        QStringList result;
        for (int i = 0; i < list->getRowCount(); ++i)
        {
            result << list->getValue(i);
        }
        return result;
    }

    static QStringList keys(const pdf::PDFKeyValueList* list)
    {
        QStringList result;
        for (int i = 0; i < list->getRowCount(); ++i)
        {
            result << list->getKey(i);
        }
        return result;
    }

    static bool isNear(const QRectF& a, const QRectF& b, double tolerance = 0.02)
    {
        return std::abs(a.left() - b.left()) < tolerance && std::abs(a.top() - b.top()) < tolerance &&
               std::abs(a.width() - b.width()) < tolerance && std::abs(a.height() - b.height()) < tolerance;
    }

    static QVariant value(PDFDocumentToolShell* shell, const char* parameter)
    {
        return shell->getModel()->getValue(QString::fromLatin1(parameter));
    }

    static void setValue(PDFDocumentToolShell* shell, const char* parameter, const QVariant& value)
    {
        shell->getModel()->setValue(QString::fromLatin1(parameter), value);
        AppToolShellFixture::settle();
    }

    /// The point of the page (units) on the stage, as the mouse gives it (whole pixels)
    static QPoint toStage(const GUI* gui, const QPointF& pagePoint)
    {
        return gui->getCanvas()->getStage(0)->getPageToStageTransform().map(pagePoint).toPoint();
    }

    /// The point of the page of a mouse position of the stage
    static QPointF toPage(const GUI* gui, const QPoint& stagePoint)
    {
        return gui->getCanvas()->getStage(0)->getPageToStageTransform().inverted().map(QPointF(stagePoint));
    }

    /// The box of a preset on A4 (points of the page): 200 x 24 pt, \p distance mm from the edges it touches
    static QRectF presetBox(const QString& position, double distance = 12.0)
    {
        const double width = 200.0;
        const double height = 24.0;
        double left = (A4_WIDTH - width) * 0.5;
        if (position.endsWith(QStringLiteral("left")))
        {
            left = mm(distance);
        }
        else if (position.endsWith(QStringLiteral("right")))
        {
            left = A4_WIDTH - mm(distance) - width;
        }
        const double top = position.startsWith(QStringLiteral("top")) ? mm(distance) : A4_HEIGHT - mm(distance) - height;
        return QRectF(left, top, width, height);
    }

    /// The text of the numbers written on a page (the first text object of its content)
    static QString readNumber(const pdf::PDFDocumentPointer& document, pdf::PDFInteger pageIndex)
    {
        pdf::PDFContentEditSession session(document, pdf::PDFCMSPointer(), nullptr);
        const pdf::PDFContentContainerKey key = session.getPageKey(pageIndex);
        QString errorText;
        if (!session.loadContainer(key, nullptr, &errorText))
        {
            return QString();
        }
        const std::vector<pdf::PDFContentNodeReference> texts = ContentTestDocuments::findNodeReferences(session.getContainer(key), pdf::PDFContentNodeKind::TextObject);
        if (texts.empty())
        {
            return QString();
        }
        return pdf::PDFContentTextCommands::getModel(&session, texts.front()).getText();
    }

    /// A document of one page with the media box, the crop box and /Rotate (ISO 32000-2, 7.7.3.3, Table 31)
    static QString writeRotatedPage(const QString& filePath, const QRectF& mediaBox, const QRectF& cropBox, int rotate)
    {
        pdf::PDFDocumentBuilder builder;
        const pdf::PDFObjectReference page = builder.appendPage(mediaBox);
        builder.mergeTo(page, ContentTestDocuments::createDictionaryObject({ { "CropBox", ContentTestDocuments::createNumberArrayObject({ cropBox.left(), cropBox.top(), cropBox.right(), cropBox.bottom() }) },
                                                                             { "Rotate", pdf::PDFObject::createInteger(rotate) } }));
        pdf::PDFDocument document = builder.build();
        return AppDocumentSamples::write(document, filePath) ? filePath : QString();
    }

    /// A document of \p count A4 pages; the pages of \p brokenPages (from 0) have a /FlateDecode content stream over
    /// bytes, which are no Flate data, so their content cannot be changed
    static QString writeBrokenPages(const QString& filePath, int count, const std::set<int>& brokenPages)
    {
        pdf::PDFDocument document = ContentTestDocuments::createAppenderDocument(count, ContentTestDocuments::appenderPageContent(),
            [&brokenPages](pdf::PDFDocumentBuilder* builder, pdf::PDFObjectReference reference, int index)
            {
                ContentTestDocuments::DictionaryEntries entries = { { "MediaBox", ContentTestDocuments::createNumberArrayObject({ 0.0, 0.0, A4_WIDTH, A4_HEIGHT }) } };
                if (brokenPages.count(index))
                {
                    entries.push_back({ "Contents", ContentTestDocuments::addStreamObject(builder, { { "Filter", pdf::PDFObject::createName("FlateDecode") } },
                                                                                          ContentTestDocuments::brokenContentsUndecodableData()) });
                }
                builder->mergeTo(reference, ContentTestDocuments::createDictionaryObject(std::move(entries)));
            }, ContentTestDocuments::AppenderDocumentFinisher());
        return AppDocumentSamples::write(document, filePath) ? filePath : QString();
    }

    /// The cap height of the test family as a part of the font size: sCapHeight of "OS/2" (offset 88) / unitsPerEm of
    /// "head" (offset 18) of its font file, read here
    static double getTestCapHeight()
    {
        TrueTypeTestFonts::Tables tables;
        TrueTypeTestFonts::readFontFile(ContentTestFonts::getRepositoryFontFile(), &tables);
        const int unitsPerEm = TrueTypeTestFonts::readU16(tables["head"], 18);
        return unitsPerEm > 0 ? double(TrueTypeTestFonts::readI16(tables["OS/2"], 88)) / unitsPerEm : 0.0;
    }

    /// The width of \p text in the test family at \p fontSize: the advances of "hmtx" of its glyphs (numberOfHMetrics
    /// at the offset 34 of "hhea") / unitsPerEm
    static double getTestWidth(const QString& text, double fontSize)
    {
        TrueTypeTestFonts::Tables tables;
        TrueTypeTestFonts::readFontFile(ContentTestFonts::getRepositoryFontFile(), &tables);
        const int unitsPerEm = TrueTypeTestFonts::readU16(tables["head"], 18);
        const int metricCount = TrueTypeTestFonts::readU16(tables["hhea"], 34);
        const QRawFont rawFont = ContentTestFonts::getRawFont(ContentTestFonts::getEmbeddableFamily(), false, false);
        double units = 0.0;
        for (const quint32 glyph : rawFont.glyphIndexesForString(text))
        {
            units += TrueTypeTestFonts::readU16(tables["hmtx"], 4 * qsizetype(std::min(int(glyph), metricCount - 1)));
        }
        return unitsPerEm > 0 ? units / unitsPerEm * fontSize : 0.0;
    }

    /// The written line of a page: the end of its base line (the origin of the last item moved by its advance, ISO
    /// 32000-2, 9.4.4) and the direction of its base line, both in the page space
    struct WrittenLine
    {
        bool isValid = false;
        QString text;
        QPointF end;
        QPointF direction;
    };

    static WrittenLine readLine(const pdf::PDFDocumentPointer& document, pdf::PDFInteger pageIndex)
    {
        WrittenLine line;
        pdf::PDFContentEditSession session(document, pdf::PDFCMSPointer(), nullptr);
        const pdf::PDFContentContainerKey key = session.getPageKey(pageIndex);
        QString errorText;
        if (!session.loadContainer(key, nullptr, &errorText))
        {
            return line;
        }
        const std::vector<pdf::PDFContentNodeReference> texts = ContentTestDocuments::findNodeReferences(session.getContainer(key), pdf::PDFContentNodeKind::TextObject);
        if (texts.empty())
        {
            return line;
        }
        const pdf::PDFContentTextModel model = pdf::PDFContentTextCommands::getModel(&session, texts.front());
        if (model.getItems().empty())
        {
            return line;
        }
        const pdf::PDFContentTextModelItem& first = model.getItems().front();
        const pdf::PDFContentTextModelItem& last = model.getItems().back();
        const QTransform firstMatrix = first.textMatrix * model.getMatrix();
        line.isValid = true;
        line.text = model.getText();
        line.end = model.getMatrix().map(last.textMatrix.map(QPointF(last.advance, 0.0)));
        line.direction = firstMatrix.map(QPointF(1.0, 0.0)) - firstMatrix.map(QPointF(0.0, 0.0));
        return line;
    }

    /// The texts of the dialog of the result: its labels and the values of its facts
    static QStringList dialogTexts(pdf::PDFAppToolResultDialog* dialog)
    {
        QStringList texts;
        for (const QLabel* label : dialog->findChildren<QLabel*>())
        {
            texts << label->text();
        }
        if (dialog->getFacts())
        {
            texts << values(dialog->getFacts());
        }
        return texts;
    }

    /// A press, moves and a release of the left button on the overlay
    static void drag(Overlay* overlay, const QPoint& start, const QPoint& end)
    {
        QTest::mousePress(overlay, Qt::LeftButton, Qt::NoModifier, start);
        QTest::mouseMove(overlay, (start + end) / 2);
        QTest::mouseMove(overlay, end);
        QTest::mouseRelease(overlay, Qt::LeftButton, Qt::NoModifier, end);
        AppToolShellFixture::settle();
    }

    /// Pixels of the color in a rectangle of the picture
    static int countColor(const QImage& image, const QRect& rect, const QColor& color, int tolerance = 40)
    {
        int count = 0;
        const QRect bounded = rect.intersected(image.rect());
        for (int y = bounded.top(); y <= bounded.bottom(); ++y)
        {
            for (int x = bounded.left(); x <= bounded.right(); ++x)
            {
                const QColor pixel = image.pixelColor(x, y);
                if (std::abs(pixel.red() - color.red()) < tolerance && std::abs(pixel.green() - color.green()) < tolerance && std::abs(pixel.blue() - color.blue()) < tolerance)
                {
                    ++count;
                }
            }
        }
        return count;
    }
};

class AppToolPageNumbersTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void registered();
    void emptyState();
    void styleMenu();
    void formatMenu();
    void customFormat();
    void positionPanel();
    void mirrorAndDistance();
    void listedKeys();
    void drawing();
    void dragAndKeys();
    void alignmentToggles();
    void rangeError();
    void firstNumberError();
    void summaryAndPreview();
    void numberOnCanvas();
    void appearance();
    void runToResult();
    void sameCellEndsDrawing();
    void translatedDefaultFormat();
    void mirrorSentence();
    void captionAfterCanceledDrag();
    void drawingEdgeCases();
    void drawingDistanceAtZoom();
    void overlayCapHeightOfRun();
    void gridAccessibleDescription();
    void fontNotInstalledNote();
    void previewOnRotatedCroppedPage();
    void skippedPagesInResult();
    void openFromInsertPanel();
    void openFromToolsPage();
};

void AppToolPageNumbersTest::initTestCase()
{
    QApplication::setStyle(new pdf::PDFWidgetStyle());
    qRegisterMetaType<pdf::PDFDocumentToolResult>();

    // The numbers are written in the family of the repository (contenttestfonts.h), never in a font of the machine: it is
    // the default font of the application, so the empty family of the tool means it
    QVERIFY(ContentTestFonts::registerEmbeddableFamily());
    QApplication::setFont(QFont(ContentTestFonts::getEmbeddableFamily()));
}

void AppToolPageNumbersTest::registered()
{
    // The context registers the tool, its GUI and its pages (the start page and the page in the tab of a document)
    AppToolShellFixture fixture;
    QVERIFY(pdf::PDFDocumentToolRegistry::isImplemented(PageNumbersGuiHelper::TOOL_ID));
    QVERIFY(pdf::PDFDocumentToolGUIRegistry::getFactory(PageNumbersGuiHelper::TOOL_ID));
    QVERIFY(pdf::PDFAppToolPageRegistry::hasPage(pdf::PDFAppToolPageKind::Document, PageNumbersGuiHelper::TOOL_ID));
    QVERIFY(pdf::PDFAppToolPageRegistry::hasPage(pdf::PDFAppToolPageKind::Start, PageNumbersGuiHelper::TOOL_ID));
}

void AppToolPageNumbersTest::emptyState()
{
    // edit-page-numbers-empty: nothing placed, the callout, Position…, the confirmation disabled, Not placed yet
    using H = PageNumbersGuiHelper;
    AppToolShellFixture fixture(QSize(1440, 960));
    PDFDocumentToolShell* shell = H::open(fixture, 4);
    GUI* gui = H::gui(shell);
    QVERIFY(gui);

    QVERIFY(!gui->isPlaced());
    QCOMPARE(gui->getOverlay()->getMode(), Overlay::Mode::Empty);
    QVERIFY(gui->getEmptyCallout()->isVisible());
    QCOMPARE(gui->getEmptyCallout()->getTitleLabel()->text(), QStringLiteral("Place the number box"));
    QCOMPARE(gui->getPositionButton()->text(), QStringLiteral("Position…"));
    QCOMPARE(gui->getStyleButton()->text(), QStringLiteral("Arabic 1, 2, 3"));
    QCOMPARE(gui->getFormatButton()->text(), QStringLiteral("Page 1 of N"));
    QCOMPARE(shell->getToolbar()->getConfirmText(), QStringLiteral("Add Page Numbers"));
    QVERIFY(!shell->getToolbar()->getConfirmButton()->isEnabled());
    QCOMPARE(H::keys(gui->getSummary()), QStringList({ QStringLiteral("Pages"), QStringLiteral("Numbers"), QStringLiteral("Position"), QStringLiteral("Box") }));
    QCOMPARE(H::values(gui->getSummary()), QStringList({ QStringLiteral("All 4 pages"), QStringLiteral("1 – 4"), QStringLiteral("Not placed yet"), QStringLiteral("–") }));
    QCOMPARE(gui->getPreviewLabel()->text(), QStringLiteral("Page 1 of 4"));
    QCOMPARE(gui->getPreviewCaption()->text(), QStringLiteral("First numbered page · PDF4QT Test Sans 12 pt · Arabic 1, 2, 3"));
    QCOMPARE(shell->getStatusMessage(), QStringLiteral("Choose a position for the page numbers"));

    // The first selected page is the page of the preview
    QCOMPARE(gui->getPreviewPage(), 0);
    QCOMPARE(gui->getCanvas()->getStage(0)->getPageIndex(), 0);
    QVERIFY(!gui->getCustomFormatPart()->isVisible());
    fixture.screenshot(QStringLiteral("edit-page-numbers-empty"));
}

void AppToolPageNumbersTest::styleMenu()
{
    // edit-page-numbers-menus-style: each style sets its parameter, the button and the preview (ISO 32000-2, 12.4.2)
    using H = PageNumbersGuiHelper;
    AppToolShellFixture fixture(QSize(1440, 960));
    PDFDocumentToolShell* shell = H::open(fixture, 4);
    GUI* gui = H::gui(shell);
    QVERIFY(gui);

    struct Expected
    {
        const char* id;
        const char* button;
        const char* preview;
    };
    for (const Expected& expected : { Expected{ "roman-upper", "Roman I, II, III", "Page I of 4" }, Expected{ "roman-lower", "Roman i, ii, iii", "Page i of 4" },
                                      Expected{ "letters-upper", "Letters A, B, C", "Page A of 4" }, Expected{ "letters-lower", "Letters a, b, c", "Page a of 4" },
                                      Expected{ "arabic", "Arabic 1, 2, 3", "Page 1 of 4" } })
    {
        gui->getStyleButton()->click();
        AppToolShellFixture::settle();
        pdf::PDFTileRow* row = gui->getStyleRow(QString::fromLatin1(expected.id));
        QVERIFY(row && row->isVisible());
        row->click();
        AppToolShellFixture::settle();
        QCOMPARE(H::value(shell, Tool::PARAMETER_STYLE).toString(), QString::fromLatin1(expected.id));
        QCOMPARE(gui->getStyleButton()->text(), QString::fromUtf8(expected.button));
        QCOMPARE(gui->getPreviewLabel()->text(), QString::fromUtf8(expected.preview));
        QVERIFY(gui->getStyleRow(QString::fromLatin1(expected.id))->isChecked());
    }

    // The rows of the frame: the titles and the samples
    QCOMPARE(gui->getStyleRow(QStringLiteral("roman-upper"))->getTitle(), QStringLiteral("Uppercase roman numerals"));
    QCOMPARE(gui->getStyleRow(QStringLiteral("letters-lower"))->getDescription(), QStringLiteral("a, b, c, …"));
}

void AppToolPageNumbersTest::formatMenu()
{
    // edit-page-numbers-menus-format: the presets are the strings of the format (what is written), the samples have no
    // thousands separator (decision 2); Custom… shows the field of the format
    using H = PageNumbersGuiHelper;
    AppToolShellFixture fixture(QSize(1440, 960));
    PDFDocumentToolShell* shell = H::open(fixture, 4);
    GUI* gui = H::gui(shell);
    QVERIFY(gui);

    QCOMPARE(GUI::getFormatPresets(), QStringList({ QStringLiteral("@"), QStringLiteral("@ / #"), QStringLiteral("Page @"), QStringLiteral("Page @ of #") }));
    QCOMPARE(gui->getFormatRow(0)->getDescription(), QStringLiteral("1"));
    QCOMPARE(gui->getFormatRow(1)->getDescription(), QStringLiteral("1 / 4"));
    QCOMPARE(gui->getFormatRow(2)->getDescription(), QStringLiteral("Page 1"));
    QCOMPARE(gui->getFormatRow(3)->getDescription(), QStringLiteral("Page 1 of 4"));
    QCOMPARE(gui->getFormatRow(4)->getTitle(), QStringLiteral("Custom…"));
    QVERIFY(gui->getFormatRow(3)->isChecked());

    const QStringList buttons = { QStringLiteral("1"), QStringLiteral("1 / N"), QStringLiteral("Page 1"), QStringLiteral("Page 1 of N") };
    const QStringList previews = { QStringLiteral("1"), QStringLiteral("1 / 4"), QStringLiteral("Page 1"), QStringLiteral("Page 1 of 4") };
    for (int index : { 0, 1, 2, 3 })
    {
        gui->getFormatButton()->click();
        AppToolShellFixture::settle();
        gui->getFormatRow(index)->click();
        AppToolShellFixture::settle();
        QCOMPARE(H::value(shell, Tool::PARAMETER_FORMAT).toString(), GUI::getFormatPresets().at(index));
        QCOMPARE(gui->getFormatButton()->text(), buttons.at(index));
        QCOMPARE(gui->getPreviewLabel()->text(), previews.at(index));
        QVERIFY(!gui->getCustomFormatPart()->isVisible());
    }

    // The samples follow the style and the first number
    H::setValue(shell, Tool::PARAMETER_STYLE, QStringLiteral("roman-lower"));
    H::setValue(shell, Tool::PARAMETER_FIRST_NUMBER, qlonglong(9));
    QCOMPARE(gui->getFormatRow(1)->getDescription(), QStringLiteral("ix / 4"));

    // Custom…: the field in Appearance with the format of now, the focus in it
    gui->getFormatButton()->click();
    AppToolShellFixture::settle();
    gui->getFormatRow(GUI::FORMAT_CUSTOM_INDEX)->click();
    AppToolShellFixture::settle();
    QVERIFY(gui->getCustomFormatPart()->isVisible());
    QCOMPARE(gui->getCustomFormatField()->text(), QStringLiteral("Page @ of #"));
    QVERIFY(gui->getCustomFormatField()->hasFocus());
    QCOMPARE(shell->getStatusMessage(), QStringLiteral("Custom format: @ is the number, # the page count"));
}

void AppToolPageNumbersTest::customFormat()
{
    // edit-page-numbers-custom-format: a format of no preset is Custom; "@@" writes "@" and "##" "#"; a format of spaces
    // only is refused by the core and its reason is under the field, the confirmation disabled
    using H = PageNumbersGuiHelper;
    AppToolShellFixture fixture(QSize(1440, 960));
    PDFDocumentToolShell* shell = H::open(fixture, 4);
    GUI* gui = H::gui(shell);
    QVERIFY(gui);
    gui->choosePosition(QStringLiteral("bottom-center"));
    AppToolShellFixture::settle();
    gui->chooseFormatPreset(GUI::FORMAT_CUSTOM_INDEX);
    AppToolShellFixture::settle();

    // Typed into the field (the binder writes it after its delay; the keys of QTest are ASCII only)
    pdf::PDFLineEdit* field = gui->getCustomFormatField();
    QVERIFY(field);
    field->selectAll();
    QTest::keyClicks(field, QStringLiteral("- @ -"));
    QVERIFY(AppToolShellFixture::waitFor([shell]() { return H::value(shell, Tool::PARAMETER_FORMAT).toString() == QStringLiteral("- @ -"); }));
    AppToolShellFixture::settle();
    QCOMPARE(gui->getFormatButton()->text(), QStringLiteral("Custom"));
    QVERIFY(gui->getFormatRow(GUI::FORMAT_CUSTOM_INDEX)->isChecked());
    QCOMPARE(gui->getPreviewLabel()->text(), QStringLiteral("- 1 -"));
    QCOMPARE(gui->getOverlay()->getText(), QStringLiteral("- 1 -"));

    // A character outside of ASCII (the frame: "– @ –")
    H::setValue(shell, Tool::PARAMETER_FORMAT, QString::fromUtf8("– @ –"));
    QCOMPARE(gui->getPreviewLabel()->text(), QString::fromUtf8("– 1 –"));
    QVERIFY(shell->getToolbar()->getConfirmButton()->isEnabled());

    H::setValue(shell, Tool::PARAMETER_FORMAT, QStringLiteral("@@@ ## #"));
    QCOMPARE(gui->getPreviewLabel()->text(), QStringLiteral("@1 # 4"));

    // Spaces only: the reason of the core (checkFormat) under the field
    H::setValue(shell, Tool::PARAMETER_FORMAT, QStringLiteral("   "));
    const QString reason = Tool::checkFormat(QStringLiteral("   "));
    QVERIFY(!reason.isEmpty());
    QVERIFY(gui->getCustomFormatError()->isVisible());
    QCOMPARE(gui->getCustomFormatError()->text(), reason);
    QVERIFY(!shell->getToolbar()->getConfirmButton()->isEnabled());
    QCOMPARE(gui->getPreviewLabel()->text(), QStringLiteral("–"));

    // A preset again: no error, the field hidden
    gui->chooseFormatPreset(2);
    AppToolShellFixture::settle();
    QVERIFY(!gui->getCustomFormatError()->isVisible());
    QVERIFY(!gui->getCustomFormatPart()->isVisible());
    QVERIFY(shell->getToolbar()->getConfirmButton()->isEnabled());
}

void AppToolPageNumbersTest::positionPanel()
{
    // edit-page-numbers-menus-position: a cell places the box in the margin and sets the alignment of its column (one undo
    // step); the middle row is not offered; the alignment may be changed afterwards
    using H = PageNumbersGuiHelper;
    AppToolShellFixture fixture(QSize(1440, 960));
    PDFDocumentToolShell* shell = H::open(fixture, 4);
    GUI* gui = H::gui(shell);
    QVERIFY(gui);

    gui->getPositionButton()->click();
    AppToolShellFixture::settle();
    pdf::PDFAppPageNumberPositionPanel* panel = gui->getPositionPanel();
    QVERIFY(panel && panel->isVisible());
    QCOMPARE(panel->getTitleLabel()->text(), QStringLiteral("Not placed yet"));
    pdf::PDFAppPageNumberPositionGrid* grid = panel->getGrid();
    QCOMPARE(grid->getCellAt(grid->getCellRect(4).center()), -1);
    QCOMPARE(grid->getCellAt(grid->getCellRect(3).center()), -1);
    fixture.screenshot(QStringLiteral("edit-page-numbers-menus-position"));

    // The top right cell: Top right, the right alignment, the box 12 mm from the top and the right edge
    QTest::mouseClick(grid, Qt::LeftButton, Qt::NoModifier, grid->getCellRect(2).center());
    AppToolShellFixture::settle();
    QVERIFY(!panel->isVisible());
    QVERIFY(gui->isPlaced());
    QCOMPARE(H::value(shell, Tool::PARAMETER_POSITION).toString(), QStringLiteral("top-right"));
    QCOMPARE(H::value(shell, Tool::PARAMETER_ALIGNMENT).toString(), QStringLiteral("right"));
    QCOMPARE(gui->getPositionButton()->text(), QStringLiteral("Top right"));
    QCOMPARE(gui->getOverlay()->getMode(), Overlay::Mode::Placed);
    QVERIFY2(H::isNear(gui->getOverlay()->getRect(), H::presetBox(QStringLiteral("top-right"))), qPrintable(QStringLiteral("%1 %2").arg(gui->getOverlay()->getRect().left()).arg(gui->getOverlay()->getRect().top())));
    QCOMPARE(gui->getOverlay()->getAlignment(), pdf::PDFContentAppenderLinePlacement::HorizontalAnchor::Right);
    QVERIFY(gui->getAlignmentButton(QStringLiteral("right"))->isChecked());
    QVERIFY(!gui->getEmptyCallout()->isVisible());
    QVERIFY(shell->getToolbar()->getConfirmButton()->isEnabled());
    QCOMPARE(shell->getStatusMessage(), QStringLiteral("Drag the box to move it, drag a corner to resize · the preview shows the first selected page"));

    // One undo step for the position and the alignment
    QVERIFY(shell->getModel()->canUndo());
    shell->getModel()->undo();
    AppToolShellFixture::settle();
    QCOMPARE(H::value(shell, Tool::PARAMETER_POSITION).toString(), QStringLiteral("bottom-center"));
    QCOMPARE(H::value(shell, Tool::PARAMETER_ALIGNMENT).toString(), QStringLiteral("center"));
    QVERIFY(!shell->getModel()->canUndo());

    // The keys of the grid: Up from the bottom center goes to the top center, Space chooses it
    gui->getPositionButton()->click();
    AppToolShellFixture::settle();
    grid->setFocus();
    QTest::keyClick(grid, Qt::Key_Left);
    QTest::keyClick(grid, Qt::Key_Space);
    AppToolShellFixture::settle();
    QCOMPARE(H::value(shell, Tool::PARAMETER_POSITION).toString(), QStringLiteral("bottom-left"));
    QCOMPARE(H::value(shell, Tool::PARAMETER_ALIGNMENT).toString(), QStringLiteral("left"));
    QVERIFY(H::isNear(gui->getOverlay()->getRect(), H::presetBox(QStringLiteral("bottom-left"))));
    gui->getPositionButton()->click();
    AppToolShellFixture::settle();
    QTest::keyClick(grid, Qt::Key_Up);
    QTest::keyClick(grid, Qt::Key_Right);
    QTest::keyClick(grid, Qt::Key_Return);
    AppToolShellFixture::settle();
    QCOMPARE(H::value(shell, Tool::PARAMETER_POSITION).toString(), QStringLiteral("top-center"));
    QVERIFY(H::isNear(gui->getOverlay()->getRect(), H::presetBox(QStringLiteral("top-center"))));
    QCOMPARE(panel->getTitleLabel()->text(), QStringLiteral("Top center"));
}

void AppToolPageNumbersTest::mirrorAndDistance()
{
    // Mirror on even pages: on the page 2 (an even page number) the box of the top left is at the top right and the left
    // alignment is the right one; a drag there writes the box of the reference page mirrored back. Distance from the edge
    // moves a preset; it is disabled for a custom box.
    using H = PageNumbersGuiHelper;
    AppToolShellFixture fixture(QSize(1440, 960));
    PDFDocumentToolShell* shell = H::open(fixture, 4);
    GUI* gui = H::gui(shell);
    QVERIFY(gui);
    gui->choosePosition(QStringLiteral("top-left"));
    AppToolShellFixture::settle();

    // The distance of the panel (the binder writes it after its delay)
    gui->getPositionButton()->click();
    AppToolShellFixture::settle();
    pdf::PDFAppPageNumberPositionPanel* panel = gui->getPositionPanel();
    QVERIFY(panel->getDistanceSpinBox()->isEnabled());
    panel->getDistanceSpinBox()->setValue(20.0);
    QVERIFY(AppToolShellFixture::waitFor([shell]() { return H::value(shell, Tool::PARAMETER_DISTANCE).toDouble() == 20.0; }));
    AppToolShellFixture::settle();
    QVERIFY(H::isNear(gui->getOverlay()->getRect(), H::presetBox(QStringLiteral("top-left"), 20.0)));

    // Mirror: the check box of the panel
    QCheckBox* mirror = panel->getMirrorCheckBox();
    QVERIFY(mirror && mirror->isVisible());
    QCOMPARE(mirror->text(), QStringLiteral("Mirror on even pages"));
    mirror->click();
    QVERIFY(AppToolShellFixture::waitFor([shell]() { return H::value(shell, Tool::PARAMETER_MIRROR).toBool(); }));
    panel->close();
    AppToolShellFixture::settle();

    // The page 1 is odd: no change; the pages 2 - 3 put the page 2 into the preview
    QVERIFY(H::isNear(gui->getOverlay()->getRect(), H::presetBox(QStringLiteral("top-left"), 20.0)));
    H::setValue(shell, Tool::PARAMETER_PAGES, pdf::PDFDocumentToolPageSelection{ QStringLiteral("2-3"), {} }.toVariant());
    QCOMPARE(gui->getPreviewPage(), 1);
    QCOMPARE(gui->getCanvas()->getStage(0)->getPageIndex(), 1);
    QVERIFY(H::isNear(gui->getOverlay()->getRect(), H::presetBox(QStringLiteral("top-right"), 20.0)));
    QCOMPARE(gui->getOverlay()->getAlignment(), pdf::PDFContentAppenderLinePlacement::HorizontalAnchor::Right);
    QCOMPARE(gui->getOverlay()->getText(), QStringLiteral("Page 1 of 4"));

    // A drag of the mirrored box 40 px to the left: the custom box is its mirror on the reference page
    Overlay* overlay = gui->getOverlay();
    const QPoint start = overlay->getBoxRect().center().toPoint();
    H::drag(overlay, start, start - QPoint(40, 0));
    const QRectF shown = gui->getOverlay()->getRect();
    QCOMPARE(H::value(shell, Tool::PARAMETER_POSITION).toString(), QStringLiteral("custom"));
    const double expectedLeft = 210.0 - H::toMM(shown.right());
    QVERIFY2(std::abs(H::value(shell, Tool::PARAMETER_LEFT).toDouble() - expectedLeft) < 0.011, qPrintable(QString::number(H::value(shell, Tool::PARAMETER_LEFT).toDouble())));
    QVERIFY(std::abs(H::value(shell, Tool::PARAMETER_TOP).toDouble() - 20.0) < 0.011);
    QVERIFY(std::abs(shown.left() - (H::presetBox(QStringLiteral("top-right"), 20.0).left() - 40.0 / gui->getCanvas()->getStage(0)->getScale())) < 0.05);

    // A custom box has no distance from the edges
    gui->getPositionButton()->click();
    AppToolShellFixture::settle();
    QVERIFY(!panel->getDistanceSpinBox()->isEnabled());
    QCOMPARE(panel->getTitleLabel()->text(), QStringLiteral("Custom"));
    panel->close();
}

void AppToolPageNumbersTest::listedKeys()
{
    // The manual, edit-page-numbers.md, in the dialog Keyboard shortcuts: with the box focused the arrows move it by 1 pt and
    // with Shift change its size, with Ctrl the step is 10 pt; C shows the large cross while drawing, Esc takes the first
    // corner back, then ends the drawing
    using H = PageNumbersGuiHelper;
    using K = pdftest::ToolKeysTester;
    using P = pdftest::ToolPageKeysTester;
    AppToolShellFixture fixture(QSize(1440, 960));
    PDFDocumentToolShell* shell = H::open(fixture, 4);
    GUI* gui = H::gui(shell);
    QVERIFY(gui);
    const QString toolGroup = QStringLiteral("In the tool");
    const QString boxGroup = QStringLiteral("On the box");
    const QString drawGroup = QStringLiteral("While you draw on the page");
    const QString crossRow = QStringLiteral("Show or hide the large cross | C");

    // No position yet
    std::vector<pdf::PDFAppToolKeyGroup> groups = shell->getKeyGroups();
    const QString noPosition = QStringLiteral("Choose a position first");
    QCOMPARE(K::getGroupTitles(groups), QStringList({ toolGroup, boxGroup, drawGroup }));
    QVERIFY(K::getRows(groups, toolGroup).front().endsWith(QStringLiteral(" | ") + noPosition));
    QCOMPARE(K::getRows(groups, toolGroup).back(), QStringLiteral("Close the tool | Esc"));
    QCOMPARE(K::getRows(groups, boxGroup), P::getBoxRows(noPosition));
    QCOMPARE(K::getRows(groups, drawGroup), QStringList(crossRow + QStringLiteral(" | Click Draw on the page first")));

    // The box of a preset
    gui->choosePosition(QStringLiteral("bottom-center"));
    AppToolShellFixture::settle();
    groups = shell->getKeyGroups();
    QCOMPARE(K::getRows(groups, toolGroup).front().count(QStringLiteral(" | ")), 1);
    QCOMPARE(K::getRows(groups, boxGroup), P::getBoxRows());
    P::Checks checks;
    P::addBoxChecks(checks, [gui]() -> QWidget* { return gui->getOverlay(); }, [gui]() { return gui->getOverlay()->getRect(); });
    QString error = K::run(K::withoutShellKeys(groups), checks, QStringList(), QStringList(drawGroup));
    QVERIFY2(error.isEmpty(), qPrintable(error));

    // The drawing: C and Esc
    gui->startDrawing();
    AppToolShellFixture::settle();
    groups = shell->getKeyGroups();
    QVERIFY(K::getRows(groups, toolGroup).front().endsWith(QStringLiteral(" | End the drawing first")));
    QCOMPARE(K::getRows(groups, toolGroup).back(), QStringLiteral("End the drawing | Esc"));
    QCOMPARE(K::getRows(groups, boxGroup), P::getBoxRows(QStringLiteral("End the drawing first")));
    QCOMPARE(K::getRows(groups, drawGroup), QStringList(crossRow));
    Overlay* overlay = gui->getOverlay();
    checks.clear();
    checks[QStringLiteral("Show or hide the large cross")] = [overlay](const QKeySequence& sequence)
    {
        const bool isShown = overlay->isCrossShown();
        QVERIFY(K::focus(overlay));
        P::press(overlay, sequence);
        QCOMPARE(overlay->isCrossShown(), !isShown);
        P::press(overlay, sequence);
        QCOMPARE(overlay->isCrossShown(), isShown);
    };
    error = K::run(groups, checks, QStringList(), QStringList({ toolGroup, boxGroup }));
    QVERIFY2(error.isEmpty(), qPrintable(error));

    // With the first corner Esc takes it back, the next one ends the drawing; the tool stays
    QTest::mouseClick(overlay, Qt::LeftButton, Qt::NoModifier, H::toStage(gui, QPointF(100.0, 700.0)));
    AppToolShellFixture::settle();
    QVERIFY(overlay->getFirstCorner().has_value());
    QCOMPARE(K::getRows(shell->getKeyGroups(), toolGroup).back(), QStringLiteral("Forget the first corner | Esc"));
    P::press(overlay, QKeySequence(Qt::Key_Escape));
    QVERIFY(!overlay->getFirstCorner().has_value() && gui->isDrawing());
    QCOMPARE(K::getRows(shell->getKeyGroups(), toolGroup).back(), QStringLiteral("End the drawing | Esc"));
    P::press(overlay, QKeySequence(Qt::Key_Escape));
    QVERIFY(!gui->isDrawing());
    QCOMPARE(shell->getState(), PDFDocumentToolShell::State::Editing);

    // No page to number
    gui->choosePosition(QStringLiteral("bottom-center"));
    pdf::PDFDocumentToolPageSelection noPage;
    noPage.isNone = true;
    H::setValue(shell, Tool::PARAMETER_PAGES, noPage.toVariant());
    QVERIFY(K::getRows(shell->getKeyGroups(), toolGroup).front().endsWith(QStringLiteral(" | Choose a page first")));
}

void AppToolPageNumbersTest::drawing()
{
    // edit-page-numbers-drawing: Draw on the page, two clicks give the corners (a custom box of the first selected page),
    // a right click starts over, C shows the large cross, Esc starts over with a corner and ends the drawing without one
    using H = PageNumbersGuiHelper;
    AppToolShellFixture fixture(QSize(1440, 960));
    PDFDocumentToolShell* shell = H::open(fixture, 4);
    GUI* gui = H::gui(shell);
    QVERIFY(gui);
    QAction* escape = shell->findChild<QAction*>(QStringLiteral("toolEscape"));
    QVERIFY(escape);
    QPointer<PDFDocumentToolShell> shellGuard(shell);
    QPointer<GUI> guiGuard(gui);

    gui->getPositionButton()->click();
    AppToolShellFixture::settle();
    gui->getPositionPanel()->getDrawRow()->click();
    AppToolShellFixture::settle();
    Overlay* overlay = gui->getOverlay();
    QVERIFY(gui->isDrawing());
    QCOMPARE(gui->getPositionButton()->text(), QStringLiteral("Draw on the page"));
    QVERIFY(!gui->getEmptyCallout()->isVisible());
    QVERIFY(!shell->getToolbar()->getConfirmButton()->isEnabled());
    QCOMPARE(shell->getStatusMessage(), QStringLiteral("Number box: click the first corner · C shows the large cross"));

    // C: the large cross
    QVERIFY(!overlay->isCrossShown());
    QTest::keyClick(overlay, Qt::Key_C);
    QVERIFY(overlay->isCrossShown());

    // The first corner, then a right click starts over
    const QPoint first = H::toStage(gui, QPointF(100.0, 700.0));
    QTest::mouseClick(overlay, Qt::LeftButton, Qt::NoModifier, first);
    AppToolShellFixture::settle();
    QVERIFY(overlay->getFirstCorner().has_value());
    QCOMPARE(shell->getStatusMessage(), QStringLiteral("Number box: click the opposite corner · right-click starts over · C shows the large cross"));
    QTest::mouseClick(overlay, Qt::RightButton, Qt::NoModifier, first + QPoint(30, 10));
    AppToolShellFixture::settle();
    QVERIFY(!overlay->getFirstCorner().has_value());
    QVERIFY(gui->isDrawing());

    // Esc with a corner starts over, the tool stays
    QTest::mouseClick(overlay, Qt::LeftButton, Qt::NoModifier, first);
    AppToolShellFixture::settle();
    QVERIFY(overlay->getFirstCorner().has_value());
    escape->trigger();
    AppToolShellFixture::settle();
    QVERIFY(shellGuard && guiGuard && shellGuard->getState() == PDFDocumentToolShell::State::Editing);
    QVERIFY(!overlay->getFirstCorner().has_value());
    QVERIFY(gui->isDrawing());

    // The two corners in the reverse order: the box between them in millimeters of the page (rounded to 0.01 mm)
    const QPoint second = H::toStage(gui, QPointF(300.0, 740.0));
    QTest::mouseClick(overlay, Qt::LeftButton, Qt::NoModifier, second);
    QTest::mouseMove(overlay, first);
    QTest::mouseClick(overlay, Qt::LeftButton, Qt::NoModifier, first);
    AppToolShellFixture::settle();
    QVERIFY(!gui->isDrawing());
    QVERIFY(gui->isPlaced());
    const QPointF a = H::toPage(gui, first);
    const QPointF b = H::toPage(gui, second);
    QCOMPARE(H::value(shell, Tool::PARAMETER_POSITION).toString(), QStringLiteral("custom"));
    QVERIFY(std::abs(H::value(shell, Tool::PARAMETER_LEFT).toDouble() - H::toMM(a.x())) < 0.006);
    QVERIFY(std::abs(H::value(shell, Tool::PARAMETER_TOP).toDouble() - H::toMM(a.y())) < 0.006);
    QVERIFY(std::abs(H::value(shell, Tool::PARAMETER_WIDTH).toDouble() - H::toMM(b.x() - a.x())) < 0.011);
    QVERIFY(std::abs(H::value(shell, Tool::PARAMETER_HEIGHT).toDouble() - H::toMM(b.y() - a.y())) < 0.011);
    QCOMPARE(gui->getPositionButton()->text(), QStringLiteral("Custom"));
    QVERIFY(shell->getToolbar()->getConfirmButton()->isEnabled());

    // Draw on the page again and Esc without a corner: the drawing ends, the box stays, the tool stays open
    gui->startDrawing();
    QVERIFY(gui->isDrawing());
    QCOMPARE(gui->getEscapeModeName(), QStringLiteral("Draw on the page"));
    escape->trigger();
    AppToolShellFixture::settle();
    QVERIFY(shellGuard && guiGuard && shellGuard->getState() == PDFDocumentToolShell::State::Editing);
    QVERIFY(!gui->isDrawing());
    QCOMPARE(gui->getOverlay()->getMode(), Overlay::Mode::Placed);
    QVERIFY(shell->getState() == PDFDocumentToolShell::State::Editing);
    QVERIFY(!gui->handleEscape());
}

void AppToolPageNumbersTest::dragAndKeys()
{
    // A drag inside of the box moves it, a drag of a corner changes its size, the arrows move it by a unit and Shift + an
    // arrow changes its size: each makes the position custom (one undo step)
    using H = PageNumbersGuiHelper;
    AppToolShellFixture fixture(QSize(1440, 960));
    PDFDocumentToolShell* shell = H::open(fixture, 4);
    GUI* gui = H::gui(shell);
    QVERIFY(gui);
    gui->choosePosition(QStringLiteral("bottom-center"));
    AppToolShellFixture::settle();
    const double scale = gui->getCanvas()->getStage(0)->getScale();
    QVERIFY(scale > 0.0);
    const QRectF preset = H::presetBox(QStringLiteral("bottom-center"));

    Overlay* overlay = gui->getOverlay();
    QSignalSpy chosen(overlay, &Overlay::rectChosen);
    const QPoint center = overlay->getBoxRect().center().toPoint();
    H::drag(overlay, center, center + QPoint(40, -30));
    QCOMPARE(chosen.count(), 1);
    QCOMPARE(H::value(shell, Tool::PARAMETER_POSITION).toString(), QStringLiteral("custom"));
    QVERIFY(std::abs(H::value(shell, Tool::PARAMETER_LEFT).toDouble() - H::toMM(preset.left() + 40.0 / scale)) < 0.011);
    QVERIFY(std::abs(H::value(shell, Tool::PARAMETER_TOP).toDouble() - H::toMM(preset.top() - 30.0 / scale)) < 0.011);
    QVERIFY(std::abs(H::value(shell, Tool::PARAMETER_WIDTH).toDouble() - H::toMM(200.0)) < 0.011);
    QCOMPARE(H::values(gui->getSummary()).at(2), QStringLiteral("Custom"));

    // One undo step returns the preset
    shell->getModel()->undo();
    AppToolShellFixture::settle();
    QCOMPARE(H::value(shell, Tool::PARAMETER_POSITION).toString(), QStringLiteral("bottom-center"));
    QVERIFY(H::isNear(gui->getOverlay()->getRect(), preset));

    // The bottom right corner 30 px to the right and 10 px down
    overlay = gui->getOverlay();
    const QPoint corner = overlay->getHandleRect(Overlay::Part::BottomRight).center().toPoint();
    H::drag(overlay, corner, corner + QPoint(30, 10));
    QVERIFY(std::abs(H::value(shell, Tool::PARAMETER_WIDTH).toDouble() - H::toMM(200.0 + 30.0 / scale)) < 0.011);
    QVERIFY(std::abs(H::value(shell, Tool::PARAMETER_HEIGHT).toDouble() - H::toMM(24.0 + 10.0 / scale)) < 0.011);
    QVERIFY(std::abs(H::value(shell, Tool::PARAMETER_LEFT).toDouble() - H::toMM(preset.left())) < 0.011);
    shell->getModel()->undo();
    AppToolShellFixture::settle();

    // The keys: Right moves the box by one unit (1/72 inch), Shift + Down makes it higher by one unit
    overlay = gui->getOverlay();
    overlay->setFocus();
    QVERIFY(overlay->hasFocus());
    QTest::keyClick(overlay, Qt::Key_Right);
    AppToolShellFixture::settle();
    QCOMPARE(H::value(shell, Tool::PARAMETER_POSITION).toString(), QStringLiteral("custom"));
    QVERIFY(std::abs(H::value(shell, Tool::PARAMETER_LEFT).toDouble() - H::toMM(preset.left() + 1.0)) < 0.011);
    QTest::keyClick(gui->getOverlay(), Qt::Key_Down, Qt::ShiftModifier);
    AppToolShellFixture::settle();
    QVERIFY(std::abs(H::value(shell, Tool::PARAMETER_HEIGHT).toDouble() - H::toMM(25.0)) < 0.011);
    QVERIFY(std::abs(H::value(shell, Tool::PARAMETER_TOP).toDouble() - H::toMM(preset.top())) < 0.011);

    // Ctrl moves by ten units
    QTest::keyClick(gui->getOverlay(), Qt::Key_Up, Qt::ControlModifier);
    AppToolShellFixture::settle();
    QVERIFY(std::abs(H::value(shell, Tool::PARAMETER_TOP).toDouble() - H::toMM(preset.top() - 10.0)) < 0.011);

    // The box is reachable by the keyboard only when it is placed
    QCOMPARE(gui->getOverlay()->focusPolicy(), Qt::StrongFocus);
}

void AppToolPageNumbersTest::alignmentToggles()
{
    // The three toggles of the toolbar: one is checked, a click writes the alignment, the number follows
    using H = PageNumbersGuiHelper;
    AppToolShellFixture fixture(QSize(1440, 960));
    PDFDocumentToolShell* shell = H::open(fixture, 4);
    GUI* gui = H::gui(shell);
    QVERIFY(gui);
    gui->choosePosition(QStringLiteral("bottom-left"));
    AppToolShellFixture::settle();
    QVERIFY(gui->getAlignmentButton(QStringLiteral("left"))->isChecked());

    gui->getAlignmentButton(QStringLiteral("center"))->click();
    AppToolShellFixture::settle();
    QCOMPARE(H::value(shell, Tool::PARAMETER_ALIGNMENT).toString(), QStringLiteral("center"));
    QCOMPARE(H::value(shell, Tool::PARAMETER_POSITION).toString(), QStringLiteral("bottom-left"));
    QVERIFY(gui->getAlignmentButton(QStringLiteral("center"))->isChecked());
    QVERIFY(!gui->getAlignmentButton(QStringLiteral("left"))->isChecked());
    QCOMPARE(gui->getOverlay()->getAlignment(), pdf::PDFContentAppenderLinePlacement::HorizontalAnchor::Center);

    gui->getAlignmentButton(QStringLiteral("right"))->click();
    AppToolShellFixture::settle();
    QCOMPARE(H::value(shell, Tool::PARAMETER_ALIGNMENT).toString(), QStringLiteral("right"));
    QCOMPARE(gui->getOverlay()->getAlignment(), pdf::PDFContentAppenderLinePlacement::HorizontalAnchor::Right);

    // The number ends at the right edge of the box, the middle of the line in the middle of the box: the widths and the cap
    // height of the font file of the test family (hmtx, "OS/2" sCapHeight; the rule of the core, contract 7 of the
    // appender) at 12 pt x the zoom of the stage - not the formula of the overlay; a pixel of the hinting allowed
    qreal scale = 0.0;
    const QPointF origin = gui->getOverlay()->getTextOrigin(&scale);
    const double stageScale = gui->getCanvas()->getStage(0)->getScale();
    const QRectF box = gui->getOverlay()->getBoxRect();
    QVERIFY(std::abs(origin.x() + H::getTestWidth(gui->getOverlay()->getText(), 12.0) * stageScale - box.right()) < 1.0);
    QVERIFY(std::abs(origin.y() - H::getTestCapHeight() * 12.0 * stageScale * 0.5 - box.center().y()) < 0.05);
    QVERIFY(std::abs(scale * Overlay::REFERENCE_PIXEL_SIZE - 12.0 * stageScale) < 0.001);
}

void AppToolPageNumbersTest::rangeError()
{
    // edit-page-numbers-range-error: a range with an error is not written (the binder), the confirmation is disabled, the
    // summary says Invalid range, the status Fix the page range to continue
    using H = PageNumbersGuiHelper;
    AppToolShellFixture fixture(QSize(1440, 960));
    PDFDocumentToolShell* shell = H::open(fixture, 4);
    GUI* gui = H::gui(shell);
    QVERIFY(gui);
    gui->choosePosition(QStringLiteral("bottom-center"));
    AppToolShellFixture::settle();
    QVERIFY(shell->getToolbar()->getConfirmButton()->isEnabled());

    pdf::PDFPageSelection* selection = gui->getPageSelection();
    selection->setMode(pdf::PDFPageSelection::Mode::Range);
    selection->setRange(QStringLiteral("3-1, 9"));
    AppToolShellFixture::settle();
    QVERIFY(!selection->getRangeError().isEmpty());
    QVERIFY(gui->hasRangeError());
    QVERIFY(!shell->getToolbar()->getConfirmButton()->isEnabled());
    QCOMPARE(H::values(gui->getSummary()).at(0), QStringLiteral("Invalid range"));
    QCOMPARE(H::values(gui->getSummary()).at(1), QStringLiteral("–"));
    QCOMPARE(H::values(gui->getSummary()).at(2), QStringLiteral("Bottom center"));
    QCOMPARE(shell->getStatusMessage(), QStringLiteral("Fix the page range to continue"));

    // A valid range: two pages
    selection->setRange(QStringLiteral("2-3"));
    AppToolShellFixture::settle();
    QVERIFY(!gui->hasRangeError());
    QVERIFY(shell->getToolbar()->getConfirmButton()->isEnabled());
    QCOMPARE(H::values(gui->getSummary()).at(0), QStringLiteral("2 pages"));
    QCOMPARE(H::values(gui->getSummary()).at(1), QStringLiteral("1 – 2"));
}

void AppToolPageNumbersTest::firstNumberError()
{
    // First number: the Roman numerals end at 3999 (MMMCMXCIX, the bound of the core); 3998 on 4 pages gives 4001, the
    // reason of the core is under the field and the confirmation is disabled
    using H = PageNumbersGuiHelper;
    AppToolShellFixture fixture(QSize(1440, 960));
    PDFDocumentToolShell* shell = H::open(fixture, 4);
    GUI* gui = H::gui(shell);
    QVERIFY(gui);
    gui->choosePosition(QStringLiteral("bottom-center"));
    H::setValue(shell, Tool::PARAMETER_STYLE, QStringLiteral("roman-upper"));
    QVERIFY(!gui->getFirstNumberError()->isVisible());

    gui->getFirstNumberSpinBox()->setValue(3998);
    QVERIFY(AppToolShellFixture::waitFor([shell]() { return H::value(shell, Tool::PARAMETER_FIRST_NUMBER).toLongLong() == 3998; }));
    AppToolShellFixture::settle();
    const QString reason = Tool::checkNumbers(pdf::PDFPageLabel::NumberingStyle::UppercaseRoman, 3998, 4);
    QVERIFY(!reason.isEmpty());
    QVERIFY(gui->getFirstNumberError()->isVisible());
    QCOMPARE(gui->getFirstNumberError()->text(), reason);
    QVERIFY(!shell->getToolbar()->getConfirmButton()->isEnabled());
    QCOMPARE(H::values(gui->getSummary()).at(1), QStringLiteral("–"));

    // Arabic numbers have no such bound: 3998 - 4001
    H::setValue(shell, Tool::PARAMETER_STYLE, QStringLiteral("arabic"));
    QVERIFY(!gui->getFirstNumberError()->isVisible());
    QVERIFY(shell->getToolbar()->getConfirmButton()->isEnabled());
    QCOMPARE(H::values(gui->getSummary()).at(1), QStringLiteral("3,998 – 4,001"));
    QCOMPARE(gui->getPreviewLabel()->text(), QStringLiteral("Page 3998 of 4"));
}

void AppToolPageNumbersTest::summaryAndPreview()
{
    // Summary: Pages, Numbers in the style, Position, Box in points; Preview: the text of the first numbered page (no
    // thousands separator, decision 2) and its caption
    using H = PageNumbersGuiHelper;
    AppToolShellFixture fixture(QSize(1440, 960));
    PDFDocumentToolShell* shell = H::open(fixture, 4);
    GUI* gui = H::gui(shell);
    QVERIFY(gui);
    gui->choosePosition(QStringLiteral("bottom-center"));
    AppToolShellFixture::settle();
    QCOMPARE(H::values(gui->getSummary()), QStringList({ QStringLiteral("All 4 pages"), QStringLiteral("1 – 4"), QStringLiteral("Bottom center"), QStringLiteral("200 × 24 pt") }));

    H::setValue(shell, Tool::PARAMETER_FIRST_NUMBER, qlonglong(5));
    H::setValue(shell, Tool::PARAMETER_STYLE, QStringLiteral("roman-lower"));
    QCOMPARE(H::values(gui->getSummary()).at(1), QStringLiteral("v – viii"));
    QCOMPARE(gui->getPreviewLabel()->text(), QStringLiteral("Page v of 4"));
    QCOMPARE(gui->getPreviewCaption()->text(), QStringLiteral("First numbered page · PDF4QT Test Sans 12 pt · Roman i, ii, iii"));

    H::setValue(shell, Tool::PARAMETER_FONT_SIZE, 10.5);
    H::setValue(shell, Tool::PARAMETER_WIDTH, H::toMM(150.0));
    QCOMPARE(gui->getPreviewCaption()->text(), QStringLiteral("First numbered page · PDF4QT Test Sans 10.5 pt · Roman i, ii, iii"));
    QCOMPARE(H::values(gui->getSummary()).at(3), QStringLiteral("150 × 24 pt"));

    // The pages 3 - 4: the page 3 is the first numbered one
    H::setValue(shell, Tool::PARAMETER_PAGES, pdf::PDFDocumentToolPageSelection{ QStringLiteral("3-4"), {} }.toVariant());
    QCOMPARE(H::values(gui->getSummary()).at(0), QStringLiteral("2 pages"));
    QCOMPARE(H::values(gui->getSummary()).at(1), QStringLiteral("v – vi"));
    QCOMPARE(gui->getPreviewPage(), 2);
    QCOMPARE(gui->getCanvas()->getTitleLabel()->text(), QStringLiteral("Page 3 · number preview"));
    QCOMPARE(gui->getCanvas()->getCaptionLabel(0)->text(), QStringLiteral("Page v of 4 · drag the box or its corners"));
}

void AppToolPageNumbersTest::numberOnCanvas()
{
    // The number is drawn in the box in its color (a color of the document, not of the theme): red pixels inside of the
    // box, none of them outside of it on any side ("Page 1 of 4" at 18 pt, centered, is narrower and lower than the box
    // of 200 x 24 pt)
    using H = PageNumbersGuiHelper;
    AppToolShellFixture fixture(QSize(1440, 960));
    PDFDocumentToolShell* shell = H::open(fixture, 4);
    GUI* gui = H::gui(shell);
    QVERIFY(gui);
    gui->choosePosition(QStringLiteral("bottom-center"));
    H::setValue(shell, Tool::PARAMETER_FONT_SIZE, 18.0);
    H::setValue(shell, Tool::PARAMETER_COLOR, QColor(255, 0, 0));
    Overlay* overlay = gui->getOverlay();
    QCOMPARE(overlay->getColor(), QColor(255, 0, 0));
    QCOMPARE(overlay->getText(), QStringLiteral("Page 1 of 4"));

    QImage image(overlay->size(), QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::white);
    overlay->render(&image, QPoint(), QRegion(), QWidget::DrawChildren);
    const QRect box = overlay->getBoxRect().toAlignedRect();
    const int inside = H::countColor(image, box.adjusted(2, 2, -2, -2), QColor(255, 0, 0));
    QVERIFY2(inside > 20, qPrintable(QString::number(inside)));
    QCOMPARE(H::countColor(image, image.rect(), QColor(255, 0, 0)), H::countColor(image, box, QColor(255, 0, 0)));
}

void AppToolPageNumbersTest::appearance()
{
    // Appearance: the families of the system (no fonts of the document, decision 1), the size in points, the round color
    // swatches
    using H = PageNumbersGuiHelper;
    AppToolShellFixture fixture(QSize(1440, 960));
    PDFDocumentToolShell* shell = H::open(fixture, 4);
    GUI* gui = H::gui(shell);
    QVERIFY(gui);

    pdf::PDFComboBox* fonts = gui->getFontComboBox();
    QCOMPARE(fonts->currentText(), ContentTestFonts::getEmbeddableFamily());
    QVERIFY(fonts->findData(ContentTestFonts::getEmbeddableFamily()) >= 0);
    QCOMPARE(gui->getFontSizeSpinBox()->value(), 12.0);
    QCOMPARE(gui->getFontSizeSpinBox()->suffix(), QStringLiteral(" pt"));

    // A family of the list: written from the event loop
    QVERIFY(ContentTestFonts::registerRestrictedFamily());
    QMetaObject::invokeMethod(QGuiApplication::instance(), "fontDatabaseChanged");
    AppToolShellFixture::settle();
    const int index = fonts->findData(ContentTestFonts::getRestrictedFamily());
    QVERIFY(index >= 0);
    fonts->setCurrentIndex(index);
    Q_EMIT fonts->activated(index);
    AppToolShellFixture::settle();
    QCOMPARE(H::value(shell, Tool::PARAMETER_FONT_FAMILY).toString(), ContentTestFonts::getRestrictedFamily());
    QCOMPARE(gui->getPreviewCaption()->text(), QStringLiteral("First numbered page · PDF4QT Test Restricted 12 pt · Arabic 1, 2, 3"));

    // A swatch: its canonical color
    pdf::PDFColorSwatchRow* colors = gui->getColorRow();
    int redIndex = -1;
    for (int i = 0; i < colors->getSwatchCount(); ++i)
    {
        if (colors->getEntry(i).token == pdf::PDFThemeColors::AnnotationRed)
        {
            redIndex = i;
        }
    }
    QVERIFY(redIndex >= 0);
    colors->getSwatch(redIndex)->click();
    AppToolShellFixture::settle();
    const QColor written = shell->getModel()->getValue(QStringLiteral("color")).value<QColor>().isValid() ? shell->getModel()->getValue(QStringLiteral("color")).value<QColor>()
                                                                                                         : QColor::fromString(shell->getModel()->getValue(QStringLiteral("color")).toString());
    QCOMPARE(written.rgb(), colors->getEntry(redIndex).canonicalColor.rgb());
    QCOMPARE(gui->getOverlay()->getColor().rgb(), colors->getEntry(redIndex).canonicalColor.rgb());
}

void AppToolPageNumbersTest::runToResult()
{
    // edit-page-numbers-done: the result dialog "Page numbers added to 3 pages"; Keep in this tab writes the numbers into
    // the pages ("Page 1 of 3" ... "Page 3 of 3")
    using H = PageNumbersGuiHelper;
    AppToolShellFixture fixture(QSize(1440, 960));
    pdf::PDFAppDocumentTab* tab = nullptr;
    PDFDocumentToolShell* shell = H::open(fixture, 3, &tab);
    GUI* gui = H::gui(shell);
    QVERIFY(gui && tab);
    gui->choosePosition(QStringLiteral("bottom-center"));
    AppToolShellFixture::settle();
    QCOMPARE(gui->getRunParameters().value(QStringLiteral("fontFamily")).toString(), ContentTestFonts::getEmbeddableFamily());

    shell->confirm();
    QVERIFY(AppToolShellFixture::waitForState(shell, PDFDocumentToolShell::State::Deciding));
    pdf::PDFAppToolResultDialog* dialog = shell->getResultDialog();
    QVERIFY(dialog);
    bool hasTitle = false;
    for (const QLabel* label : dialog->findChildren<QLabel*>())
    {
        hasTitle = hasTitle || label->text() == QStringLiteral("Page numbers added to 3 pages");
    }
    QVERIFY(hasTitle);
    QCOMPARE(dialog->getSelectedChoice(), pdf::PDFAppToolResultDialog::Choice::Keep);

    // Nothing of the tool below the result dialog
    QVERIFY(!gui->getStyleButton()->isEnabled());
    QVERIFY(gui->getOverlay()->isInactive());

    dialog->getConfirmButton()->click();
    QVERIFY(AppToolShellFixture::waitFor([tab]() { return !H::readNumber(tab->getDocument()->getDocument(), 0).isEmpty(); }));
    const pdf::PDFDocumentPointer document = tab->getDocument()->getDocument();
    QCOMPARE(H::readNumber(document, 0), QStringLiteral("Page 1 of 3"));
    QCOMPARE(H::readNumber(document, 1), QStringLiteral("Page 2 of 3"));
    QCOMPARE(H::readNumber(document, 2), QStringLiteral("Page 3 of 3"));
}

void AppToolPageNumbersTest::openFromInsertPanel()
{
    // The tile Page numbers of the panel Insert of the document opens the tool in the tab of the document
    using H = PageNumbersGuiHelper;
    AppToolShellFixture fixture(QSize(1440, 960));
    pdf::PDFAppDocumentTab* tab = H::openReady(fixture, H::writePages(fixture.path(QStringLiteral("Insert.pdf")), 2));
    QVERIFY(tab);
    pdf::PDFAppDocumentToolbar* toolbar = tab->getView()->getToolbar();
    pdf::PDFAppInsertPanel* insert = qobject_cast<pdf::PDFAppInsertPanel*>(toolbar->openPanel(pdf::PDFAppDocumentToolbar::Panel::Insert));
    QVERIFY(insert);
    AppToolShellFixture::settle();
    insert->getPageNumbersTile()->click();
    QVERIFY(AppToolShellFixture::waitFor([tab]() { return AppToolShellFixture::getShell(tab) != nullptr; }));
    PDFDocumentToolShell* shell = AppToolShellFixture::getShell(tab);
    QVERIFY(shell->getTool());
    QCOMPARE(shell->getTool()->getId(), H::TOOL_ID);
    QVERIFY(H::gui(shell));
}

void AppToolPageNumbersTest::openFromToolsPage()
{
    // The row of the Tools page opens the start page of the tool (it asks for a document)
    using H = PageNumbersGuiHelper;
    AppToolShellFixture fixture(QSize(1440, 960));
    fixture.openTools(QStringLiteral("/tools"));
    pdf::PDFToolRow* row = fixture.findToolRow(H::TOOL_ID);
    QVERIFY(row);
    row->click();
    AppToolShellFixture::settle();
    pdf::PDFToolStartPage* page = fixture.page<pdf::PDFToolStartPage>();
    QVERIFY(page);
    QCOMPARE(page->getToolId(), H::TOOL_ID);
    QCOMPARE(fixture.currentRoute(), QStringLiteral("/tools/edit.page-numbers"));
}

void AppToolPageNumbersTest::sameCellEndsDrawing()
{
    // R8b-2: the cell of the position, which is chosen already, during Draw on the page: the drawing ends and the parts
    // say the placed box - the button its position, the confirmation enabled, the status and the caption of a placed box
    using H = PageNumbersGuiHelper;
    AppToolShellFixture fixture(QSize(1440, 960));
    PDFDocumentToolShell* shell = H::open(fixture, 4);
    GUI* gui = H::gui(shell);
    QVERIFY(gui);
    gui->choosePosition(QStringLiteral("bottom-center"));
    AppToolShellFixture::settle();
    gui->startDrawing();
    AppToolShellFixture::settle();
    QVERIFY(gui->isDrawing());
    QCOMPARE(gui->getPositionButton()->text(), QStringLiteral("Draw on the page"));
    QVERIFY(!shell->getToolbar()->getConfirmButton()->isEnabled());

    // Space on the chosen cell of the panel (the cell of the keyboard is the chosen one)
    gui->getPositionButton()->click();
    AppToolShellFixture::settle();
    pdf::PDFAppPageNumberPositionGrid* grid = gui->getPositionPanel()->getGrid();
    grid->setFocus();
    QCOMPARE(grid->getFocusIndex(), 7);
    QTest::keyClick(grid, Qt::Key_Space);
    AppToolShellFixture::settle();

    QVERIFY(!gui->isDrawing());
    QCOMPARE(gui->getOverlay()->getMode(), Overlay::Mode::Placed);
    QCOMPARE(gui->getPositionButton()->text(), QStringLiteral("Bottom center"));
    QVERIFY(shell->getToolbar()->getConfirmButton()->isEnabled());
    QCOMPARE(shell->getStatusMessage(), QStringLiteral("Drag the box to move it, drag a corner to resize · the preview shows the first selected page"));
    QCOMPARE(gui->getCanvas()->getCaptionLabel(0)->text(), QStringLiteral("Page 1 of 4 · drag the box or its corners"));
}

void AppToolPageNumbersTest::translatedDefaultFormat()
{
    // R8b-3: in a translated interface the tool starts with its translated preset "Page @ of #" (here "Seite @ von #"), not
    // with the English default of the core: the button is the preset (its title is not translated here), the field of
    // the custom format stays hidden, no step of Undo; the run writes the translated text
    using H = PageNumbersGuiHelper;
    AppToolShellFixture fixture(QSize(1440, 960));
    PageNumbersTestTranslator translator;
    QVERIFY(QCoreApplication::installTranslator(&translator));
    pdf::PDFAppDocumentTab* tab = nullptr;
    PDFDocumentToolShell* shell = H::open(fixture, 2, &tab);
    GUI* gui = H::gui(shell);
    const bool isOpen = gui && tab;
    const QString format = isOpen ? H::value(shell, Tool::PARAMETER_FORMAT).toString() : QString();
    const QString button = isOpen ? gui->getFormatButton()->text() : QString();
    const bool isCustomShown = isOpen && gui->getCustomFormatPart()->isVisible();
    const bool canUndo = isOpen && shell->getModel()->canUndo();
    const QString preview = isOpen ? gui->getPreviewLabel()->text() : QString();
    QString written;
    if (isOpen)
    {
        gui->choosePosition(QStringLiteral("bottom-center"));
        AppToolShellFixture::settle();
        shell->confirm();
        if (AppToolShellFixture::waitForState(shell, PDFDocumentToolShell::State::Deciding) && shell->getResultDialog())
        {
            shell->getResultDialog()->getConfirmButton()->click();
            AppToolShellFixture::waitFor([tab]() { return !PageNumbersGuiHelper::readNumber(tab->getDocument()->getDocument(), 0).isEmpty(); });
            written = H::readNumber(tab->getDocument()->getDocument(), 1);
        }
    }
    QCoreApplication::removeTranslator(&translator);

    QVERIFY(isOpen);
    QCOMPARE(format, QStringLiteral("Seite @ von #"));
    QCOMPARE(button, QStringLiteral("Page 1 of N"));
    QVERIFY(!isCustomShown);
    QVERIFY(!canUndo);
    QCOMPARE(preview, QStringLiteral("Seite 1 von 2"));
    QCOMPARE(written, QStringLiteral("Seite 2 von 2"));
}

void AppToolPageNumbersTest::mirrorSentence()
{
    // R8b-8: the sentence under Mirror on even pages is true for every cell (the one of the frame said left and right)
    using H = PageNumbersGuiHelper;
    AppToolShellFixture fixture(QSize(1440, 960));
    PDFDocumentToolShell* shell = H::open(fixture, 4);
    GUI* gui = H::gui(shell);
    QVERIFY(gui);
    gui->getPositionButton()->click();
    AppToolShellFixture::settle();
    const pdf::PDFLabel* sentence = gui->getPositionPanel()->findChild<pdf::PDFLabel*>(QStringLiteral("pageNumberMirrorText"));
    QVERIFY(sentence && sentence->isVisible());
    QCOMPARE(sentence->text(), QStringLiteral("On even pages of the document the number goes to the opposite side of the page."));
    gui->getPositionPanel()->close();
}

void AppToolPageNumbersTest::captionAfterCanceledDrag()
{
    // R8b-9: Esc during a drag returns the box and the caption of the number; a drag back to its start chooses nothing and
    // gives the caption back too
    using H = PageNumbersGuiHelper;
    AppToolShellFixture fixture(QSize(1440, 960));
    PDFDocumentToolShell* shell = H::open(fixture, 4);
    GUI* gui = H::gui(shell);
    QVERIFY(gui);
    QAction* escape = shell->findChild<QAction*>(QStringLiteral("toolEscape"));
    QVERIFY(escape);
    gui->choosePosition(QStringLiteral("bottom-center"));
    AppToolShellFixture::settle();
    const QString placedCaption = QStringLiteral("Page 1 of 4 · drag the box or its corners");
    QLabel* caption = gui->getCanvas()->getCaptionLabel(0);
    QCOMPARE(caption->text(), placedCaption);

    Overlay* overlay = gui->getOverlay();
    const QPoint start = overlay->getBoxRect().center().toPoint();
    QTest::mousePress(overlay, Qt::LeftButton, Qt::NoModifier, start);
    QTest::mouseMove(overlay, start + QPoint(30, -20));
    AppToolShellFixture::settle();
    QVERIFY2(caption->text().startsWith(QStringLiteral("Box 200 × 24 pt")), qPrintable(caption->text()));
    escape->trigger();
    AppToolShellFixture::settle();
    QCOMPARE(caption->text(), placedCaption);
    QVERIFY(H::isNear(gui->getOverlay()->getRect(), H::presetBox(QStringLiteral("bottom-center"))));
    QTest::mouseRelease(overlay, Qt::LeftButton, Qt::NoModifier, start + QPoint(30, -20));
    AppToolShellFixture::settle();
    QCOMPARE(H::value(shell, Tool::PARAMETER_POSITION).toString(), QStringLiteral("bottom-center"));

    // A drag back to its start
    QTest::mousePress(overlay, Qt::LeftButton, Qt::NoModifier, start);
    QTest::mouseMove(overlay, start + QPoint(30, 0));
    AppToolShellFixture::settle();
    QVERIFY(caption->text().startsWith(QStringLiteral("Box ")));
    QTest::mouseMove(overlay, start);
    QTest::mouseRelease(overlay, Qt::LeftButton, Qt::NoModifier, start);
    AppToolShellFixture::settle();
    QCOMPARE(caption->text(), placedCaption);
    QCOMPARE(H::value(shell, Tool::PARAMETER_POSITION).toString(), QStringLiteral("bottom-center"));
}

void AppToolPageNumbersTest::drawingEdgeCases()
{
    // R8b-10, R8c-4: the one distance of both ways of drawing is the drag distance of the platform (read from the style
    // hints for the input of the row, 10 px by default): a second click closer than it to the first click is ignored -
    // the drawing waits and the status says why; a farther click places the box. A press at one corner, a drag and the
    // release at the other corner draw the box between them (in millimeters of the page, rounded to 0.01 mm).
    using H = PageNumbersGuiHelper;
    AppToolShellFixture fixture(QSize(1440, 960));
    PDFDocumentToolShell* shell = H::open(fixture, 4);
    GUI* gui = H::gui(shell);
    QVERIFY(gui);
    Overlay* overlay = gui->getOverlay();
    const int distance = QGuiApplication::styleHints()->startDragDistance();
    QVERIFY(distance > 0);
    QCOMPARE(Overlay::getDrawDistance(), qreal(distance));
    const int near = distance - 1;

    gui->startDrawing();
    AppToolShellFixture::settle();
    const QPoint first = H::toStage(gui, QPointF(100.0, 700.0));
    QTest::mouseClick(overlay, Qt::LeftButton, Qt::NoModifier, first);
    AppToolShellFixture::settle();
    QTest::mouseClick(overlay, Qt::LeftButton, Qt::NoModifier, first + QPoint(near, near));
    AppToolShellFixture::settle();
    QVERIFY(gui->isDrawing());
    QVERIFY(overlay->getFirstCorner().has_value());
    QVERIFY(overlay->isCornerTooClose());
    QCOMPARE(shell->getStatusMessage(), QStringLiteral("Number box: the corners are too close · click the opposite corner farther away · right-click starts over"));
    QVERIFY(!shell->getModel()->canUndo());

    const QPoint second = H::toStage(gui, QPointF(260.0, 730.0));
    QTest::mouseClick(overlay, Qt::LeftButton, Qt::NoModifier, second);
    AppToolShellFixture::settle();
    QVERIFY(!gui->isDrawing());
    QCOMPARE(H::value(shell, Tool::PARAMETER_POSITION).toString(), QStringLiteral("custom"));
    QVERIFY(std::abs(H::value(shell, Tool::PARAMETER_WIDTH).toDouble() - H::toMM(H::toPage(gui, second).x() - H::toPage(gui, first).x())) < 0.011);

    // A press-drag-release
    gui->startDrawing();
    AppToolShellFixture::settle();
    const QPoint a = H::toStage(gui, QPointF(120.0, 600.0));
    const QPoint b = H::toStage(gui, QPointF(320.0, 650.0));
    QTest::mousePress(overlay, Qt::LeftButton, Qt::NoModifier, a);
    QTest::mouseMove(overlay, (a + b) / 2);
    QTest::mouseMove(overlay, b);
    QTest::mouseRelease(overlay, Qt::LeftButton, Qt::NoModifier, b);
    AppToolShellFixture::settle();
    QVERIFY(!gui->isDrawing());
    QCOMPARE(gui->getOverlay()->getMode(), Overlay::Mode::Placed);
    const QPointF pageA = H::toPage(gui, a);
    const QPointF pageB = H::toPage(gui, b);
    QVERIFY(std::abs(H::value(shell, Tool::PARAMETER_LEFT).toDouble() - H::toMM(pageA.x())) < 0.006);
    QVERIFY(std::abs(H::value(shell, Tool::PARAMETER_TOP).toDouble() - H::toMM(pageA.y())) < 0.006);
    QVERIFY(std::abs(H::value(shell, Tool::PARAMETER_WIDTH).toDouble() - H::toMM(pageB.x() - pageA.x())) < 0.011);
    QVERIFY(std::abs(H::value(shell, Tool::PARAMETER_HEIGHT).toDouble() - H::toMM(pageB.y() - pageA.y())) < 0.011);

    // A click (a press and a release at one place) is still the first corner only
    gui->startDrawing();
    AppToolShellFixture::settle();
    QTest::mouseClick(overlay, Qt::LeftButton, Qt::NoModifier, a);
    AppToolShellFixture::settle();
    QVERIFY(gui->isDrawing());
    QVERIFY(overlay->getFirstCorner().has_value());
    QVERIFY(!overlay->isCornerTooClose());

    // R8c-4: a release closer than the distance to its press is a click (a hand jitter, not a drag): the drawing keeps its
    // first corner, nothing is chosen
    gui->startDrawing();
    AppToolShellFixture::settle();
    QTest::mousePress(overlay, Qt::LeftButton, Qt::NoModifier, a);
    QTest::mouseMove(overlay, a + QPoint(near, 0));
    QTest::mouseRelease(overlay, Qt::LeftButton, Qt::NoModifier, a + QPoint(near, 0));
    AppToolShellFixture::settle();
    QVERIFY(gui->isDrawing());
    QVERIFY(overlay->getFirstCorner().has_value());
    QVERIFY(std::abs(overlay->getFirstCorner()->x() - H::toPage(gui, a).x()) < 1e-9);

    // R8c-2: a click 10 px below the bottom edge of the page (the gray area of the stage, which the overlay covers): its
    // corner is bounded to the edge, but the press and the release are one point - the drawing keeps its first corner. A
    // second click 2 px (at most the distance - 1) beside it, also outside of the page, is ignored: the two clicks are
    // compared as they were clicked, never a bounded corner against a raw point
    gui->startDrawing();
    AppToolShellFixture::settle();
    const QPoint below = H::toStage(gui, QPointF(150.0, H::A4_HEIGHT)) + QPoint(0, 10);
    QVERIFY(overlay->rect().contains(below));
    QVERIFY(H::toPage(gui, below).y() > H::A4_HEIGHT);
    QTest::mouseClick(overlay, Qt::LeftButton, Qt::NoModifier, below);
    AppToolShellFixture::settle();
    QVERIFY(gui->isDrawing());
    QVERIFY(overlay->getFirstCorner().has_value());
    QVERIFY(std::abs(overlay->getFirstCorner()->y() - H::A4_HEIGHT) < 1e-6);
    QVERIFY(!overlay->isCornerTooClose());
    QTest::mouseClick(overlay, Qt::LeftButton, Qt::NoModifier, below + QPoint(std::min(2, near), 0));
    AppToolShellFixture::settle();
    QVERIFY(gui->isDrawing());
    QVERIFY(overlay->isCornerTooClose());
    QCOMPARE(H::value(shell, Tool::PARAMETER_POSITION).toString(), QStringLiteral("custom"));
    QVERIFY(std::abs(H::value(shell, Tool::PARAMETER_TOP).toDouble() - H::toMM(pageA.y())) < 0.006);
}

void AppToolPageNumbersTest::drawingDistanceAtZoom()
{
    // R8c-4: the distance is in pixels of the stage at any zoom. A page of 120 x 80 pt fits the stage at a zoom of 400 %
    // or more (read from the stage): a second click closer than the drag distance of the platform to the first one (less
    // than a millimeter of the page) is ignored; one beyond it (here 3 mm farther on the same line) draws - a long flat
    // box is allowed, its height grows to the minimum of the core (1 mm)
    using H = PageNumbersGuiHelper;
    AppToolShellFixture fixture(QSize(1440, 960));
    pdf::PDFAppDocumentTab* tab = H::openReady(fixture, H::writeRotatedPage(fixture.path(QStringLiteral("Small.pdf")), QRectF(0, 0, 120, 80), QRectF(0, 0, 120, 80), 0));
    QVERIFY(tab);
    PDFDocumentToolShell* shell = fixture.openTool(tab, H::TOOL_ID);
    AppToolShellFixture::settle();
    GUI* gui = H::gui(shell);
    QVERIFY(gui);
    const double scale = gui->getCanvas()->getStage(0)->getScale();
    QVERIFY2(scale >= 4.0, qPrintable(QString::number(scale)));
    const int distance = QGuiApplication::styleHints()->startDragDistance();
    QVERIFY(distance > 0);

    Overlay* overlay = gui->getOverlay();
    gui->startDrawing();
    AppToolShellFixture::settle();
    const QPoint first = H::toStage(gui, QPointF(20.0, 30.0));
    QTest::mouseClick(overlay, Qt::LeftButton, Qt::NoModifier, first);
    AppToolShellFixture::settle();
    QTest::mouseClick(overlay, Qt::LeftButton, Qt::NoModifier, first + QPoint(distance - 1, 0));
    AppToolShellFixture::settle();
    QVERIFY(gui->isDrawing());
    QVERIFY(overlay->isCornerTooClose());
    QVERIFY(!shell->getModel()->canUndo());

    const QPoint far = first + QPoint(distance + int(std::ceil(H::mm(3.0) * scale)), 0);
    QTest::mouseClick(overlay, Qt::LeftButton, Qt::NoModifier, far);
    AppToolShellFixture::settle();
    QVERIFY(!gui->isDrawing());
    QCOMPARE(H::value(shell, Tool::PARAMETER_POSITION).toString(), QStringLiteral("custom"));
    QVERIFY(std::abs(H::value(shell, Tool::PARAMETER_WIDTH).toDouble() - H::toMM(H::toPage(gui, far).x() - H::toPage(gui, first).x())) < 0.011);
    QVERIFY(std::abs(H::value(shell, Tool::PARAMETER_HEIGHT).toDouble() - Tool::MINIMUM_BOX_SIDE_MM) < 0.011);
}

void AppToolPageNumbersTest::overlayCapHeightOfRun()
{
    // R8c-9: the preview draws by the cap height of the run (Overlay::setCapHeight - the value the core gives every line of
    // a run), not by the font of the stage: with 0.3 of the font size (no font has it here) the base line is 0.5 x 0.3 x
    // 12 pt x the zoom of the stage below the middle of the box, whatever font draws the number
    using H = PageNumbersGuiHelper;
    AppToolShellFixture fixture(QSize(1440, 960));
    PDFDocumentToolShell* shell = H::open(fixture, 4);
    GUI* gui = H::gui(shell);
    QVERIFY(gui);
    gui->choosePosition(QStringLiteral("bottom-center"));
    AppToolShellFixture::settle();
    Overlay* overlay = gui->getOverlay();
    QCOMPARE(overlay->getFontSize(), 12.0);
    const double stageScale = gui->getCanvas()->getStage(0)->getScale();
    QVERIFY(stageScale > 0.0);

    overlay->setCapHeight(0.3);
    QCOMPARE(overlay->getCapHeight(), 0.3);
    qreal scale = 0.0;
    const QPointF origin = overlay->getTextOrigin(&scale);
    const double expectedBaseLine = overlay->getBoxRect().center().y() + 0.5 * 0.3 * 12.0 * stageScale;
    QVERIFY2(std::abs(origin.y() - expectedBaseLine) < 1e-6, qPrintable(QStringLiteral("%1 %2").arg(origin.y()).arg(expectedBaseLine)));
}

void AppToolPageNumbersTest::gridAccessibleDescription()
{
    // R8b-6: the grid gives a screen reader the cell of the keyboard and whether it is the chosen one (as PDFAnchorGrid):
    // the title of the position of the core, ", chosen" for the chosen cell
    using H = PageNumbersGuiHelper;
    AppToolShellFixture fixture(QSize(1440, 960));
    PDFDocumentToolShell* shell = H::open(fixture, 4);
    GUI* gui = H::gui(shell);
    QVERIFY(gui);
    gui->getPositionButton()->click();
    AppToolShellFixture::settle();
    pdf::PDFAppPageNumberPositionGrid* grid = gui->getPositionPanel()->getGrid();
    QCOMPARE(grid->accessibleName(), QStringLiteral("Position on the page"));
    QCOMPARE(grid->accessibleDescription(), QStringLiteral("Bottom center"));
    grid->setFocus();
    QTest::keyClick(grid, Qt::Key_Left);
    QCOMPARE(grid->accessibleDescription(), QStringLiteral("Bottom left"));
    QTest::keyClick(grid, Qt::Key_Up);
    QCOMPARE(grid->accessibleDescription(), QStringLiteral("Top left"));
    QTest::keyClick(grid, Qt::Key_Space);
    AppToolShellFixture::settle();
    QCOMPARE(H::value(shell, Tool::PARAMETER_POSITION).toString(), QStringLiteral("top-left"));

    gui->getPositionButton()->click();
    AppToolShellFixture::settle();
    QCOMPARE(grid->accessibleDescription(), QStringLiteral("Top left, chosen"));
    QTest::keyClick(grid, Qt::Key_Right);
    QCOMPARE(grid->accessibleDescription(), QStringLiteral("Top center"));
    gui->getPositionPanel()->close();
}

void AppToolPageNumbersTest::fontNotInstalledNote()
{
    // R8b-14: a stored family, which the system does not have, is the first item of the list with a note under the field
    // before the run; an installed family has no note
    using H = PageNumbersGuiHelper;
    AppToolShellFixture fixture(QSize(1440, 960));
    PDFDocumentToolShell* shell = H::open(fixture, 4);
    GUI* gui = H::gui(shell);
    QVERIFY(gui);
    QVERIFY(gui->getFontNote());
    QVERIFY(gui->getFontNote()->isHidden());

    const QString family = QStringLiteral("PDF4QT Family Which Does Not Exist");
    QVERIFY(!QFontDatabase::hasFamily(family));
    H::setValue(shell, Tool::PARAMETER_FONT_FAMILY, family);
    QVERIFY(!gui->getFontNote()->isHidden());
    QCOMPARE(gui->getFontNote()->text(), QStringLiteral("This font is not installed. A similar font is used."));
    QCOMPARE(gui->getFontComboBox()->currentText(), family);
    QCOMPARE(gui->getFontComboBox()->itemText(0), family);

    H::setValue(shell, Tool::PARAMETER_FONT_FAMILY, ContentTestFonts::getEmbeddableFamily());
    QVERIFY(gui->getFontNote()->isHidden());
}

void AppToolPageNumbersTest::previewOnRotatedCroppedPage()
{
    // R8b-5: the preview against the written number on a page with /Rotate 90 and a crop box. The media box 595 x 842 pt,
    // the crop box [50 50 545 792] (495 x 742 pt), turned clockwise when displayed (ISO 32000-2, 7.7.3.3, Table 31): the
    // visible page is 742 x 495 pt. Bottom right: the box 200 x 24 pt 12 mm from the right and the bottom edge -
    // (742 - 12 mm - 200, 495 - 12 mm - 24); on the stage at its origin + the box x the zoom. The number (right aligned)
    // ends at the right edge of the box, its base line half of the cap height of the test family (sCapHeight / unitsPerEm
    // of its font file) x 12 pt below the middle of the box. The written line: the anchor (742 - 12 mm, 495 - 12 mm - 12)
    // of the visible page is (50 + y, 50 + x) of the page space, the base line runs up (0, 1) and ends half of the cap
    // height x 12 to the right of the anchor (the y axis of the text turned by 90 degrees is (-1, 0)).
    using H = PageNumbersGuiHelper;
    AppToolShellFixture fixture(QSize(1440, 960));
    pdf::PDFAppDocumentTab* tab = H::openReady(fixture, H::writeRotatedPage(fixture.path(QStringLiteral("Rotated.pdf")), QRectF(0, 0, 595, 842), QRectF(QPointF(50, 50), QPointF(545, 792)), 90));
    QVERIFY(tab);
    PDFDocumentToolShell* shell = fixture.openTool(tab, H::TOOL_ID);
    AppToolShellFixture::settle();
    GUI* gui = H::gui(shell);
    QVERIFY(gui);
    gui->choosePosition(QStringLiteral("bottom-right"));
    AppToolShellFixture::settle();

    const pdf::PDFAppToolPageStage* stage = gui->getCanvas()->getStage(0);
    QVERIFY(std::abs(stage->getPageSize().width() - 742.0) < 0.01 && std::abs(stage->getPageSize().height() - 495.0) < 0.01);
    const double d = H::mm(12.0);
    const QRectF box(742.0 - d - 200.0, 495.0 - d - 24.0, 200.0, 24.0);
    Overlay* overlay = gui->getOverlay();
    QVERIFY2(H::isNear(overlay->getRect(), box), qPrintable(QStringLiteral("%1 %2").arg(overlay->getRect().left()).arg(overlay->getRect().top())));
    const double scale = stage->getScale();
    const QPointF origin = stage->getPageToStageTransform().map(QPointF(0.0, 0.0));
    const QRectF widgetBox(origin + box.topLeft() * scale, box.size() * scale);
    QVERIFY(H::isNear(overlay->getBoxRect(), widgetBox, 0.05));

    // The drawn base line and the end of the line (the widths of the font file, a pixel of the hinting allowed)
    qreal textScale = 0.0;
    const QPointF textOrigin = overlay->getTextOrigin(&textScale);
    const double capHeight = H::getTestCapHeight();
    QVERIFY(capHeight > 0.5 && capHeight < 0.8);
    QVERIFY2(std::abs(textOrigin.y() - (widgetBox.center().y() + 0.5 * capHeight * 12.0 * scale)) < 0.05, qPrintable(QString::number(textOrigin.y())));
    const QString text = overlay->getText();
    QCOMPARE(text, QStringLiteral("Page 1 of 1"));
    QVERIFY2(std::abs(textOrigin.x() + H::getTestWidth(text, 12.0) * scale - widgetBox.right()) < 1.0, qPrintable(QString::number(textOrigin.x())));

    // The number is drawn inside of the box. The red ink is counted with its antialiased edges (red above the half,
    // green and blue below it): at 12 pt a font engine without stem darkening covers only a few pixels fully
    H::setValue(shell, Tool::PARAMETER_COLOR, QColor(255, 0, 0));
    QCOMPARE(overlay->getColor(), QColor(255, 0, 0));
    QImage image(overlay->size(), QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::white);
    overlay->render(&image, QPoint(), QRegion(), QWidget::DrawChildren);
    const QRect boxPixels = overlay->getBoxRect().toAlignedRect();
    constexpr int INK_TOLERANCE = 128;
    const int inside = H::countColor(image, boxPixels, QColor(255, 0, 0), INK_TOLERANCE);
    QVERIFY2(inside > 20, qPrintable(QString::number(inside)));
    QCOMPARE(H::countColor(image, image.rect(), QColor(255, 0, 0), INK_TOLERANCE), inside);

    // A drag of the box 40 px to the left and 30 px up: the custom box in millimeters of the visible page
    const QPoint start = overlay->getBoxRect().center().toPoint();
    H::drag(overlay, start, start + QPoint(-40, -30));
    QCOMPARE(H::value(shell, Tool::PARAMETER_POSITION).toString(), QStringLiteral("custom"));
    QVERIFY(std::abs(H::value(shell, Tool::PARAMETER_LEFT).toDouble() - H::toMM(box.left() - 40.0 / scale)) < 0.011);
    QVERIFY(std::abs(H::value(shell, Tool::PARAMETER_TOP).toDouble() - H::toMM(box.top() - 30.0 / scale)) < 0.011);
    QVERIFY(std::abs(H::value(shell, Tool::PARAMETER_WIDTH).toDouble() - H::toMM(200.0)) < 0.011);
    shell->getModel()->undo();
    AppToolShellFixture::settle();
    QCOMPARE(H::value(shell, Tool::PARAMETER_POSITION).toString(), QStringLiteral("bottom-right"));

    // The written number
    shell->confirm();
    QVERIFY(AppToolShellFixture::waitForState(shell, PDFDocumentToolShell::State::Deciding));
    QVERIFY(shell->getResultDialog());
    shell->getResultDialog()->getConfirmButton()->click();
    QVERIFY(AppToolShellFixture::waitFor([tab]() { return H::readLine(tab->getDocument()->getDocument(), 0).isValid; }));
    const H::WrittenLine line = H::readLine(tab->getDocument()->getDocument(), 0);
    QCOMPARE(line.text, QStringLiteral("Page 1 of 1"));
    const QPointF anchor(50.0 + (495.0 - d - 12.0), 50.0 + (742.0 - d));
    const QPointF expectedEnd = anchor + QPointF(0.5 * capHeight * 12.0, 0.0);
    QVERIFY2(std::abs(line.end.x() - expectedEnd.x()) < 0.02 && std::abs(line.end.y() - expectedEnd.y()) < 0.02,
             qPrintable(QStringLiteral("%1 %2").arg(line.end.x()).arg(line.end.y())));
    QVERIFY(std::abs(line.direction.x()) < 1e-6 && std::abs(line.direction.y() - 1.0) < 1e-6);
}

void AppToolPageNumbersTest::skippedPagesInResult()
{
    // R8b-4: two pages, whose content cannot be changed (the 2nd and the 5th of 5): the dialog of the result names them
    // ("Skipped", "2 pages · 2, 5"), the other pages get their numbers
    using H = PageNumbersGuiHelper;
    AppToolShellFixture fixture(QSize(1440, 960));
    pdf::PDFAppDocumentTab* tab = H::openReady(fixture, H::writeBrokenPages(fixture.path(QStringLiteral("Broken.pdf")), 5, { 1, 4 }));
    QVERIFY(tab);
    PDFDocumentToolShell* shell = fixture.openTool(tab, H::TOOL_ID);
    AppToolShellFixture::settle();
    GUI* gui = H::gui(shell);
    QVERIFY(gui);
    gui->choosePosition(QStringLiteral("bottom-center"));
    AppToolShellFixture::settle();
    shell->confirm();
    QVERIFY(AppToolShellFixture::waitForState(shell, PDFDocumentToolShell::State::Deciding));
    pdf::PDFAppToolResultDialog* dialog = shell->getResultDialog();
    QVERIFY(dialog);
    const QStringList texts = H::dialogTexts(dialog);
    QVERIFY2(texts.contains(QStringLiteral("2 pages · 2, 5")), qPrintable(texts.join(QStringLiteral(" | "))));
    QVERIFY(texts.contains(QStringLiteral("Page numbers added to 3 pages")));
}

QTEST_MAIN(AppToolPageNumbersTest)
#include "tst_apptoolpagenumberstest.moc"
