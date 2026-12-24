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

// The GUI of Document Report (step 7 of phase 2, plan 2.8, 4.4, 8; package P2): the frames 484:15472 … 484:20937
// - the sections and the output (484:15472), nothing checked (484:20937), Structure as XML with its options
// (484:18196), the permission of the extraction (Q7.2), the run, whose file opens the dialog of the export, and the
// kept result (484:18811, R7-2), a section the document has nothing of (484:20505) and the preview. The run, the
// preview and the empty sections are of the core (PDFDocumentToolReport, PDFDocumentReport, package P1b).

#include "applocaleguard.h"
#include "apptoolshellfixture.h"

#include "pdfappdocument.h"
#include "pdfappdocumentsearchindex.h"
#include "pdfappdocumenttab.h"
#include "pdfappdocumentview.h"
#include "pdfapplocale.h"
#include "pdfappmainwindow.h"
#include "pdfappreportpreview.h"
#include "pdfappstatisticstable.h"
#include "pdfapptoolgui_report.h"
#include "pdfapptoolresultdialog.h"
#include "pdfapptooltoolbar.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentreader.h"
#include "pdfdocumenttextflow.h"
#include "pdfdocumenttool_report.h"
#include "pdfdocumenttoolguiregistry.h"
#include "pdfdocumenttoolregistry.h"
#include "pdfdocumenttoolshell.h"
#include "pdfdocumentwriter.h"

#include "pdfcomponentpanels.h"
#include "pdfcomponentrows.h"
#include "pdfthemefonts.h"
#include "pdfthememanager.h"
#include "pdftooltip.h"
#include "pdfwidgetstyle.h"

#include <QAccessible>
#include <QCheckBox>
#include <QColorSpace>
#include <QFile>
#include <QHelpEvent>
#include <QJsonArray>
#include <QPushButton>
#include <QScopeGuard>
#include <QToolButton>
#include <QtTest>

using pdftest::AppToolShellFixture;
using Section = pdf::PDFDocumentReportSection;
using ResultState = pdf::PDFAppToolResultState;

/// The GUI of the package and the opener of the test instead of the programs of the system
class ReportTestRegistration
{
public:
    explicit ReportTestRegistration()
    {
        const QString id = QString::fromLatin1(pdf::PDFDocumentToolReport::TOOL_ID);
        pdf::PDFDocumentToolGUIRegistry::unregisterFactory(id);
        pdf::PDFDocumentToolGUIRegistry::registerFactory(id, std::make_shared<pdf::PDFDocumentToolGUIFactoryOf<pdf::PDFAppToolGUIReport>>());
        pdf::PDFAppToolGUIReport::setFileOpener(&ReportTestRegistration::open);
        s_openedFiles.clear();
    }

    ~ReportTestRegistration()
    {
        pdf::PDFAppToolGUIReport::setFileOpener(nullptr);
    }

    static bool open(const QString& filePath)
    {
        s_openedFiles << filePath;
        return true;
    }

    static QStringList s_openedFiles;
};

QStringList ReportTestRegistration::s_openedFiles;

/// Helpers of the test
class AppToolReportTestHelper
{
public:
    AppToolReportTestHelper() = delete;

    using GUI = pdf::PDFAppToolGUIReport;

    static pdf::PDFDocumentToolShell* openTool(AppToolShellFixture& fixture, const QString& filePath = QString())
    {
        pdf::PDFAppDocumentTab* tab = fixture.open(!filePath.isEmpty() ? filePath : pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Project_Report.pdf"), 3));
        if (!tab || !AppToolShellFixture::waitFor([tab]() { return tab->getDocument()->isReady(); }))
        {
            return nullptr;
        }
        return fixture.openTool(tab, QString::fromLatin1(pdf::PDFDocumentToolReport::TOOL_ID));
    }

    /// A document of two pages, which paint with color spaces of more types and with two spot inks; the full tint of
    /// "Print Red" is 100 % magenta and yellow, the one of "Print Yellow" 100 % yellow (ISO 32000-2, 8.6.6.4)
    static QString writeColorDocument(const QString& filePath)
    {
        const QByteArray icc = QColorSpace(QColorSpace::SRgb).iccProfile();
        const auto stream = [](const QByteArray& entries, const QByteArray& data) { return "<< " + entries + " /Length " + QByteArray::number(data.size()) + " >>\nstream\n" + data + "\nendstream"; };
        const auto tint = [](const QByteArray& color) { return "<< /FunctionType 2 /Domain [0 1] /C0 [0 0 0 0] /C1 [" + color + "] /N 1 >>"; };
        const QByteArray resources = "/Resources << /ColorSpace << /Red [/Separation /Print#20Red /DeviceCMYK " + tint("0 1 1 0") + "] /Yellow [/Separation /Print#20Yellow /DeviceCMYK " + tint("0 0 1 0") +
                                     "] /Icc [/ICCBased 7 0 R] /Lab [/Lab << /WhitePoint [0.9642 1 0.8249] >>] /Two [/DeviceN [/Print#20Red /Print#20Yellow] /DeviceCMYK 8 0 R] >> >>";
        const std::vector<QByteArray> objects = {
            "<< /Type /Catalog /Pages 2 0 R >>",
            "<< /Type /Pages /Kids [3 0 R 5 0 R] /Count 2 >>",
            "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 595 842] /Contents 4 0 R " + resources + " >>",
            stream(QByteArray(), "/Red cs 1 scn 50 700 100 100 re f /Yellow cs 1 scn 200 700 100 100 re f /Two cs 0.5 0.5 scn 350 700 100 100 re f /Icc cs 0 0.4 0.8 scn 50 500 100 100 re f"),
            "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 595 842] /Contents 6 0 R " + resources + " >>",
            stream(QByteArray(), "0 0 0 1 k 50 700 100 100 re f /Lab cs 60 40 20 scn 200 700 100 100 re f /Red cs 1 scn 350 700 100 100 re f"),
            stream("/N 3", icc),
            stream("/FunctionType 4 /Domain [0 1 0 1] /Range [0 1 0 1 0 1 0 1]", "{ 0 3 1 roll 1 index add dup 1 gt { pop 1 } if 0 }"),
            "<< /Title (Brochure) /CreationDate (D:20260305140500Z) >>",
        };
        QByteArray data("%PDF-1.7\n");
        std::vector<qint64> offsets;
        for (size_t i = 0; i < objects.size(); ++i)
        {
            offsets.push_back(data.size());
            data += QByteArray::number(qint64(i + 1)) + " 0 obj\n" + objects[i] + "\nendobj\n";
        }
        const qint64 xref = data.size();
        data += "xref\n0 " + QByteArray::number(qint64(objects.size() + 1)) + "\n0000000000 65535 f \n";
        for (const qint64 offset : offsets)
        {
            data += QByteArray::number(offset).rightJustified(10, '0') + " 00000 n \n";
        }
        data += "trailer\n<< /Size " + QByteArray::number(qint64(objects.size() + 1)) + " /Root 1 0 R /Info 9 0 R >>\nstartxref\n" + QByteArray::number(xref) + "\n%%EOF\n";
        QFile file(filePath);
        return file.open(QIODevice::WriteOnly) && file.write(data) == data.size() ? filePath : QString();
    }

    /// Pixels of the image of the color
    static int countPixels(const QImage& image, const QColor& color)
    {
        int count = 0;
        for (int y = 0; y < image.height(); ++y)
        {
            for (int x = 0; x < image.width(); ++x)
            {
                count += image.pixelColor(x, y).rgb() == color.rgb() ? 1 : 0;
            }
        }
        return count;
    }

    static GUI* gui(pdf::PDFDocumentToolShell* shell)
    {
        return shell ? qobject_cast<GUI*>(shell->getGUI()) : nullptr;
    }

    static bool waitPreview(GUI* gui)
    {
        return AppToolShellFixture::waitFor([gui]() { return !gui->isPreviewPending(); });
    }

    static QStringList values(const pdf::PDFKeyValueList* list)
    {
        QStringList result;
        for (int i = 0; list && i < list->getRowCount(); ++i)
        {
            result << list->getKey(i) + QStringLiteral("=") + list->getValue(i);
        }
        return result;
    }

    static bool isConfirmEnabled(pdf::PDFDocumentToolShell* shell)
    {
        return shell->getToolbar()->getConfirmButton()->isEnabled();
    }

    static void setSection(pdf::PDFDocumentToolShell* shell, Section section, bool value)
    {
        shell->getModel()->setValue(pdf::PDFDocumentReport::getSectionId(section), value);
        AppToolShellFixture::settle();
    }
};

class AppToolReportTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanupTestCase();
    void defaultFrame();
    void nothingChecked();
    void structureAsXml();
    void permissionsOfRun();
    void runExportsAndKeepsResult();
    void discardedReportCreatedAgain();
    void sectionWithoutContent();
    void previewOfSections();
    void previewTableTitles();
    void previewTableHeads();
    void previewShortColumnsStayWhole();
    void previewColors_data();
    void previewColors();
    void colorSpacesAndInks();
    void pdfReportOpensInTab();
    void savedReportSaysWhatThePreviewDoes_data();
    void savedReportSaysWhatThePreviewDoes();
    void previewOfRepairedDocument();
    void previewCutCells_data();
    void previewCutCells();
    void xmlPreviewStopsWithItsJob();
    void screenshots();

private:
    QLocale m_locale;
};

void AppToolReportTest::initTestCase()
{
    m_locale = pdf::PDFAppLocale::getUiLocale();
    pdf::PDFAppLocale::setUiLocale(QLocale(QLocale::English, QLocale::UnitedStates));

    // The geometry of the frames is the geometry of the Fluent style (review RS7FIGMA)
    QApplication::setStyle(new pdf::PDFWidgetStyle());
}

void AppToolReportTest::cleanupTestCase()
{
    pdf::PDFAppLocale::setUiLocale(m_locale);
}

void AppToolReportTest::defaultFrame()
{
    // 484:15472: 6 of 10 sections (Basic information, Metadata, JavaScript, Named destinations, Page boxes, Structure
    // tree; the frame has 9, Color spaces came on 2026-12-24), Output Report / HTML / Short / 6 of 10 / All, Close and
    // Create Report; the format "none" of MCP is not offered
    using H = AppToolReportTestHelper;
    ReportTestRegistration registration;
    AppToolShellFixture fixture;
    pdf::PDFDocumentToolShell* shell = H::openTool(fixture);
    QVERIFY(shell);
    H::GUI* gui = H::gui(shell);
    QVERIFY(gui);
    AppToolShellFixture::settle();

    QCOMPARE(shell->getToolbar()->getCancelButton()->text(), QStringLiteral("Close"));
    QCOMPARE(shell->getToolbar()->getConfirmButton()->text(), QStringLiteral("Create Report"));
    QCOMPARE(gui->getKindMenu()->getButton()->text(), QStringLiteral("Report"));
    QCOMPARE(gui->getFormatMenu()->getButton()->text(), QStringLiteral("HTML"));
    QCOMPARE(gui->getDateMenu()->getButton()->text(), QStringLiteral("Short dates"));
    QVERIFY(gui->getFormatMenu()->getRow(QStringLiteral("none"))->isHidden());
    for (const auto& [id, title] : { std::pair("text", "Text"), std::pair("html", "HTML"), std::pair("xml", "XML"), std::pair("pdf", "PDF") })
    {
        const pdf::PDFTileRow* row = gui->getFormatMenu()->getRow(QString::fromLatin1(id));
        QVERIFY2(row && !row->isHidden(), id);
        QCOMPARE(row->getTitle(), QString::fromLatin1(title));
        QVERIFY2(!row->getDescription().isEmpty() && !row->getIconName().isEmpty(), id);
    }

    // The pages of a PDF have the usual paper of the region of the system, as a new printer job (Letter in North America;
    // the other countries with Letter are the matter of the test of the printers)
    const QLocale::Territory territory = pdf::PDFAppLocale::getRegionalLocale().territory();
    const bool isLetter = territory == QLocale::UnitedStates || territory == QLocale::Canada || territory == QLocale::Mexico;
    QCOMPARE(gui->getRunParameters().value(QString::fromLatin1(pdf::PDFDocumentToolReport::PARAMETER_PAGE_SIZE)).toString(), isLetter ? QStringLiteral("letter") : QStringLiteral("a4"));

    const std::vector<Section> included = { Section::BasicInformation, Section::Metadata, Section::JavaScript, Section::NamedDestinations, Section::PageBoxes, Section::StructureTree };
    for (const Section section : pdf::PDFDocumentReport::getSections())
    {
        const bool isIncluded = std::find(included.cbegin(), included.cend(), section) != included.cend();
        QCOMPARE(shell->getModel()->getValue(pdf::PDFDocumentReport::getSectionId(section)).toBool(), isIncluded);
        QVERIFY(gui->getSectionRow(section));
        QCOMPARE(gui->getSectionRow(section)->getTitle(), H::GUI::getSectionTitle(section));
    }
    QCOMPARE(gui->getSectionRow(Section::BasicInformation)->getTitle(), QStringLiteral("Basic information"));
    QCOMPARE(gui->getSectionRow(Section::Fonts)->getDescription(), QStringLiteral("Used fonts and how they are embedded"));

    // The sections of the document of now (the empty ones are left out, 484:20505)
    QVERIFY(H::waitPreview(gui));
    AppToolShellFixture::settle();
    const QString count = QString::number(gui->getIncludedSections().size());
    QCOMPARE(gui->getSectionsHeader()->getSubtitleLabel()->text(), count + QStringLiteral(" of 10 included"));
    const QStringList output = H::values(gui->getOutputRows());
    QCOMPARE(output, QStringList({ "Kind=Report", "Format=HTML", "Dates=Short", "Sections=" + count + " of 10","Pages=All 3" }));
    QVERIFY(gui->getPageSelection()->isVisible());
    QVERIFY(!gui->getXmlCallout()->isVisible());
    QVERIFY(H::isConfirmEnabled(shell));
    QCOMPARE(gui->getStatusText(), QStringLiteral("The report will have %1 sections. Create Report puts it together and asks for the file.").arg(count));

    // 484:20021 (RS7FIGMA): a range being written, which is not valid - Create Report Disabled and the status bar
    // of the tab says it (the range never reaches the model, so only the page selection can tell the status)
    pdf::PDFAppDocumentView* view = fixture.window->getDocumentTabs().front()->getView();
    gui->getPageSelection()->setMode(pdf::PDFPageSelection::Mode::Range);
    gui->getPageSelection()->setRange(QStringLiteral("3-1"));
    AppToolShellFixture::settle();
    QVERIFY(!H::isConfirmEnabled(shell));
    QCOMPARE(view->getToolMessage(), QStringLiteral("The page selection is not valid."));
}

void AppToolReportTest::nothingChecked()
{
    // 484:20937: no section - the canvas "Check at least one section", Sections None, Create Report Disabled
    using H = AppToolReportTestHelper;
    ReportTestRegistration registration;
    AppToolShellFixture fixture;
    pdf::PDFDocumentToolShell* shell = H::openTool(fixture);
    QVERIFY(shell);
    H::GUI* gui = H::gui(shell);
    for (const Section section : pdf::PDFDocumentReport::getSections())
    {
        H::setSection(shell, section, false);
    }

    QCOMPARE(gui->getSectionsHeader()->getSubtitleLabel()->text(), QStringLiteral("0 of 10 included"));
    QCOMPARE(gui->getCanvasMessage()->getTitle(), QStringLiteral("Check at least one section"));
    QCOMPARE(gui->getCanvasMessage()->getText(), QStringLiteral("The report is put together from the sections checked on the left."));
    QVERIFY(!gui->getPreview()->isVisible());
    QCOMPARE(H::values(gui->getOutputRows())[3], QStringLiteral("Sections=None"));
    QVERIFY(!H::isConfirmEnabled(shell));
    QCOMPARE(gui->getStatusText(), QStringLiteral("No section is checked."));

    // A check box of a row writes its parameter
    gui->getSectionRow(Section::Fonts)->setCheckBoxChecked(true);
    AppToolShellFixture::settle();
    QVERIFY(shell->getModel()->getValue(pdf::PDFDocumentReport::getSectionId(Section::Fonts)).toBool());
    QVERIFY(H::isConfirmEnabled(shell));
    QVERIFY(gui->getCharacterMapsCheckBox()->isVisible());
}

void AppToolReportTest::structureAsXml()
{
    // 484:18196: Structure as XML - Export XML, Format and Dates Disabled, the description and the callout, the XML
    // options; the two check boxes of the streams are one choice (none, hexadecimal, text)
    using H = AppToolReportTestHelper;
    using Tool = pdf::PDFDocumentToolReport;
    ReportTestRegistration registration;
    AppToolShellFixture fixture;
    pdf::PDFDocumentToolShell* shell = H::openTool(fixture);
    QVERIFY(shell);
    H::GUI* gui = H::gui(shell);
    shell->getModel()->setValue(QString::fromLatin1(Tool::PARAMETER_KIND), QString::fromLatin1(Tool::KIND_STRUCTURE_XML));
    AppToolShellFixture::settle();

    QVERIFY(gui->isStructureXml());
    QCOMPARE(shell->getToolbar()->getConfirmButton()->text(), QStringLiteral("Export XML"));
    QCOMPARE(gui->getKindMenu()->getButton()->text(), QStringLiteral("Structure as XML"));
    QVERIFY(!gui->getFormatMenu()->getButton()->isEnabled());
    QVERIFY(!gui->getDateMenu()->getButton()->isEnabled());
    QVERIFY(gui->getXmlHeader()->isVisible());
    QCOMPARE(gui->getXmlCallout()->getTitleLabel()->text(), QStringLiteral("The file can be large"));
    QVERIFY(!gui->getPageSelection()->isVisible());
    QVERIFY(!gui->getSectionsHeader()->isVisible());
    QVERIFY(H::isConfirmEnabled(shell));
    QCOMPARE(gui->getStatusText(), QStringLiteral("The whole internal structure will be exported as XML."));
    QCOMPARE(H::values(gui->getOutputRows()).first(), QStringLiteral("Kind=Structure as XML"));

    // The defaults: no streams, indented
    QCheckBox* hex = gui->getXmlOption("streamsHex");
    QCheckBox* text = gui->getXmlOption("streamsText");
    QVERIFY(hex && text && hex->isVisible());
    QVERIFY(!hex->isChecked());
    QVERIFY(!text->isChecked());
    QVERIFY(gui->getXmlOption("indent")->isChecked());

    text->click();
    AppToolShellFixture::settle();
    QVERIFY(shell->getModel()->getValue(QString::fromLatin1(Tool::PARAMETER_EXPORT_STREAMS)).toBool());
    QVERIFY(shell->getModel()->getValue(QString::fromLatin1(Tool::PARAMETER_STREAMS_AS_TEXT)).toBool());
    QVERIFY(text->isChecked());
    QVERIFY(!hex->isChecked());

    hex->click();
    AppToolShellFixture::settle();
    QVERIFY(shell->getModel()->getValue(QString::fromLatin1(Tool::PARAMETER_EXPORT_STREAMS)).toBool());
    QVERIFY(!shell->getModel()->getValue(QString::fromLatin1(Tool::PARAMETER_STREAMS_AS_TEXT)).toBool());
    QVERIFY(hex->isChecked());
    QVERIFY(!text->isChecked());

    hex->click();
    AppToolShellFixture::settle();
    QVERIFY(!shell->getModel()->getValue(QString::fromLatin1(Tool::PARAMETER_EXPORT_STREAMS)).toBool());
    QVERIFY(!hex->isChecked());
    QVERIFY(!text->isChecked());

    gui->getXmlOption("alwaysBinaryStrings")->click();
    AppToolShellFixture::settle();
    QVERIFY(shell->getModel()->getValue(QString::fromLatin1(Tool::PARAMETER_ALWAYS_BINARY_STRINGS)).toBool());
}

void AppToolReportTest::permissionsOfRun()
{
    // Q7.2: the JavaScript and the XMP of a report, the streams of the XML are extraction - bit 5 (CopyContent);
    // the other sections are reading the document
    using H = AppToolReportTestHelper;
    using Tool = pdf::PDFDocumentToolReport;
    using Permission = pdf::PDFSecurityHandler::Permission;
    ReportTestRegistration registration;
    AppToolShellFixture fixture;

    // A document with XMP: without it the section is left out as soon as the preview knows it, so what the run asks for
    // would depend on the time of the preview
    pdf::PDFDocumentReader reader(nullptr, nullptr, true, false);
    const pdf::PDFDocument sample = reader.readFromFile(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Sample.pdf"), 3));
    QCOMPARE(reader.getReadingResult(), pdf::PDFDocumentReader::Result::OK);
    pdf::PDFDocumentBuilder builder(&sample);
    builder.setCatalogMetadata("<x:xmpmeta xmlns:x=\"adobe:ns:meta/\"><rdf:RDF xmlns:rdf=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\"/></x:xmpmeta>");
    const pdf::PDFDocument document = builder.build();
    const QString filePath = fixture.path(QStringLiteral("Metadata.pdf"));
    QVERIFY(pdf::PDFDocumentWriter(nullptr).write(filePath, &document, false));

    pdf::PDFDocumentToolShell* shell = H::openTool(fixture, filePath);
    QVERIFY(shell);
    H::GUI* gui = H::gui(shell);
    QVERIFY(H::waitPreview(gui));
    AppToolShellFixture::settle();
    QVERIFY(gui->isSectionAvailable(Section::Metadata));

    QCOMPARE(gui->getRunPermissions(), std::vector<Permission>({ Permission::CopyContent }));
    H::setSection(shell, Section::JavaScript, false);
    QCOMPARE(gui->getRunPermissions(), std::vector<Permission>({ Permission::CopyContent }));
    H::setSection(shell, Section::Metadata, false);
    QVERIFY(gui->getRunPermissions().empty());

    shell->getModel()->setValue(QString::fromLatin1(Tool::PARAMETER_KIND), QString::fromLatin1(Tool::KIND_STRUCTURE_XML));
    AppToolShellFixture::settle();
    QVERIFY(gui->getRunPermissions().empty());
    shell->getModel()->setValues(H::GUI::getStreamValues(false, true));
    AppToolShellFixture::settle();
    QCOMPARE(gui->getRunPermissions(), std::vector<Permission>({ Permission::CopyContent }));
}

void AppToolReportTest::runExportsAndKeepsResult()
{
    // 484:18811: Create Report - the dialog of the export "The report is ready" (FileOnly, Save Report, the check box
    // "Open the report when it is saved"); the saved file is opened; the tool keeps its result: Create Report
    // Disabled (R7-2) until a setting changes (stale, the amber callout)
    using H = AppToolReportTestHelper;
    ReportTestRegistration registration;
    AppToolShellFixture fixture;
    pdf::PDFDocumentToolShell* shell = H::openTool(fixture);
    QVERIFY(shell);
    H::GUI* gui = H::gui(shell);
    QVERIFY(H::waitPreview(gui));
    AppToolShellFixture::settle();

    shell->getToolbar()->getConfirmButton()->click();
    QVERIFY(AppToolShellFixture::waitFor([shell]() { return shell->getResultDialog() != nullptr; }));
    AppToolShellFixture::settle();
    QPointer<pdf::PDFAppToolResultDialog> dialog = shell->getResultDialog();
    QCOMPARE(dialog->getResultKind(), pdf::PDFAppToolResultDialog::ResultKind::FileOnly);
    QCOMPARE(dialog->getConfirmButton()->text(), QStringLiteral("Save Report"));
    QVERIFY(dialog->getOpenCheckBox()->isVisible());
    QCOMPARE(dialog->getOpenCheckBox()->text(), QStringLiteral("Open the report when it is saved"));
    QCOMPARE(dialog->getFileNameField()->text(), QStringLiteral("Project_Report - report.html"));

    dialog->getOpenCheckBox()->setChecked(true);
    dialog->confirm();
    QVERIFY(AppToolShellFixture::waitFor([&dialog]() { return dialog.isNull(); }));
    AppToolShellFixture::settle();

    const QString filePath = QDir(fixture.folder()).filePath(QStringLiteral("Project_Report - report.html"));
    QFile file(filePath);
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QByteArray content = file.readAll();
    QVERIFY(content.contains("Document Report") && content.contains("Project_Report.pdf") && content.trimmed().endsWith("</html>"));
    QCOMPARE(ReportTestRegistration::s_openedFiles.size(), 1);
    QCOMPARE(QFileInfo(ReportTestRegistration::s_openedFiles.front()).fileName(), QStringLiteral("Project_Report - report.html"));

    QCOMPARE(shell->getState(), pdf::PDFDocumentToolShell::State::Editing);
    QCOMPARE(shell->getResultState(), ResultState::Current);
    QVERIFY(!H::isConfirmEnabled(shell));

    // A setting changed: stale - the callout and Create Report again
    H::setSection(shell, Section::Fonts, true);
    QCOMPARE(shell->getResultState(), ResultState::Stale);
    QVERIFY(shell->getStaleCallout());
    QVERIFY(H::isConfirmEnabled(shell));
}

void AppToolReportTest::discardedReportCreatedAgain()
{
    // 484:18811 Discard: the report is not saved, so there is no result - the tool stays in its ready state, Create
    // Report is enabled without a change of a setting (R7-2 disables it only after a result; RS7APP: it stayed
    // Disabled and the report could not be created again), no stale callout; the file is not written
    using H = AppToolReportTestHelper;
    ReportTestRegistration registration;
    AppToolShellFixture fixture;
    pdf::PDFDocumentToolShell* shell = H::openTool(fixture);
    QVERIFY(shell);
    H::GUI* gui = H::gui(shell);
    QVERIFY(H::waitPreview(gui));
    AppToolShellFixture::settle();

    shell->getToolbar()->getConfirmButton()->click();
    QVERIFY(AppToolShellFixture::waitFor([shell]() { return shell->getResultDialog() != nullptr; }));
    AppToolShellFixture::settle();
    QPointer<pdf::PDFAppToolResultDialog> dialog = shell->getResultDialog();
    QVERIFY(dialog->isExport());
    dialog->reject();
    QVERIFY(AppToolShellFixture::waitFor([&dialog]() { return dialog.isNull(); }));
    AppToolShellFixture::settle();

    QCOMPARE(shell->getState(), pdf::PDFDocumentToolShell::State::Editing);
    QCOMPARE(shell->getResultState(), ResultState::None);
    QVERIFY(!shell->getStaleCallout());
    QVERIFY(H::isConfirmEnabled(shell));
    QVERIFY(ReportTestRegistration::s_openedFiles.isEmpty());
    QVERIFY(!QFileInfo::exists(QDir(fixture.folder()).filePath(QStringLiteral("Project_Report - report.html"))));

    // Create Report again: the dialog of the export again
    shell->getToolbar()->getConfirmButton()->click();
    QVERIFY(AppToolShellFixture::waitFor([shell]() { return shell->getResultDialog() != nullptr; }));
    AppToolShellFixture::settle();
    dialog = shell->getResultDialog();
    QVERIFY(dialog && dialog->isExport());
    dialog->reject();
    QVERIFY(AppToolShellFixture::waitFor([&dialog]() { return dialog.isNull(); }));
    AppToolShellFixture::settle();
}

void AppToolReportTest::sectionWithoutContent()
{
    // 484:20505: a section the document has nothing of (the sample has no structure tree) - its check box Disabled
    // with the reason, left out of the count and of the run
    using H = AppToolReportTestHelper;
    ReportTestRegistration registration;
    AppToolShellFixture fixture;
    pdf::PDFDocumentToolShell* shell = H::openTool(fixture);
    QVERIFY(shell);
    H::GUI* gui = H::gui(shell);
    QVERIFY(H::waitPreview(gui));
    AppToolShellFixture::settle();

    QVERIFY(gui->getFacts().has_value());
    QVERIFY(!gui->isSectionAvailable(Section::StructureTree));
    pdf::PDFTileRow* row = gui->getSectionRow(Section::StructureTree);
    QVERIFY(!row->isCheckBoxEnabled());
    QVERIFY(!row->isCheckBoxChecked());
    QCOMPARE(row->getDescription(), gui->getFacts()->emptyReasons.at(Section::StructureTree));
    QVERIFY(shell->getModel()->getValue(pdf::PDFDocumentReport::getSectionId(Section::StructureTree)).toBool());
    QVERIFY(!gui->getRunParameters().value(pdf::PDFDocumentReport::getSectionId(Section::StructureTree)).toBool());

    gui->setCurrentSection(Section::StructureTree);
    QCOMPARE(gui->getStatusText(), QStringLiteral("This document has no structure tree; the section is left out."));
}

void AppToolReportTest::previewOfSections()
{
    // 484:15472: the preview "Report on Project_Report.pdf" of the data of the sections; a click on a section shows
    // it; the preview is the model of the core (never the HTML)
    using H = AppToolReportTestHelper;
    ReportTestRegistration registration;
    AppToolShellFixture fixture;
    pdf::PDFDocumentToolShell* shell = H::openTool(fixture);
    QVERIFY(shell);
    H::GUI* gui = H::gui(shell);
    QVERIFY(H::waitPreview(gui));
    AppToolShellFixture::settle();

    pdf::PDFAppReportPreview* preview = gui->getPreview();
    QVERIFY(preview->isVisible());
    QVERIFY(!gui->getPreviewData().isEmpty());
    const QStringList blocks = preview->getBlockTexts();
    QVERIFY(!blocks.isEmpty());
    QCOMPARE(blocks.front(), QStringLiteral("Report on Project_Report.pdf"));
    QVERIFY(preview->getSectionTop(pdf::PDFDocumentReport::getSectionId(Section::BasicInformation)) >= 0);
    QVERIFY(blocks.join(QLatin1Char('\n')).contains(QStringLiteral("Project_Report.pdf")));

    // 484:20505 (RS7FIGMA): a checked section the document has nothing of (the sample has no XMP and no named
    // destination) is left out of the first preview as well - only the included sections are shown
    QVERIFY(!gui->isSectionAvailable(Section::Metadata));
    QVERIFY(!gui->isSectionAvailable(Section::NamedDestinations));
    for (const Section section : pdf::PDFDocumentReport::getSections())
    {
        const std::vector<Section> included = gui->getIncludedSections();
        const bool isIncluded = std::find(included.cbegin(), included.cend(), section) != included.cend();
        QCOMPARE(preview->getSectionTop(pdf::PDFDocumentReport::getSectionId(section)) >= 0, isIncluded);
    }

    // The dates change only the model: no new job
    shell->getModel()->setValue(QString::fromLatin1(pdf::PDFDocumentToolReport::PARAMETER_DATE_FORMAT), QStringLiteral("iso"));
    QVERIFY(!gui->isPreviewPending());
    QCOMPARE(gui->getDateMenu()->getButton()->text(), QStringLiteral("ISO dates"));
}

void AppToolReportTest::previewTableTitles()
{
    // The owner 2026-12-24: the tables of a section with more of them have their titles in the preview as in the PDF
    // ("Page 1", "Pages 2-3" of Page boxes); the only table of a section has none, its section says the same
    const auto createTable = [](const QString& title, const QString& value)
    {
        pdf::PDFDocumentToolTable table;
        table.title = title;
        table.addColumn(QStringLiteral("box"), QStringLiteral("Box"), pdf::PDFDocumentToolTableValueType::Text);
        table.addRow({ value });
        return table;
    };

    pdf::PDFDocumentToolTableSection report;
    report.title = QStringLiteral("Report");
    pdf::PDFDocumentToolTableSection* inks = report.addSection(QStringLiteral("inks"), QStringLiteral("Inks"));
    inks->addTable(createTable(QStringLiteral("Inks of the document"), QStringLiteral("Cyan")));
    pdf::PDFDocumentToolTableSection* boxes = report.addSection(QStringLiteral("boxes"), QStringLiteral("Page boxes"));
    boxes->addTable(createTable(QStringLiteral("Page 1"), QStringLiteral("Media box")));
    boxes->addTable(createTable(QStringLiteral("Pages 2-3"), QStringLiteral("Crop box")));

    pdf::PDFAppReportPreview preview;
    preview.setReport(report);
    preview.resize(774, preview.heightForWidth(774));
    QCOMPARE(preview.getBlockTexts(), QStringList({ QStringLiteral("Report"), QStringLiteral("Inks"), QStringLiteral("Box|Cyan"), QStringLiteral("Page boxes"),
                                                    QStringLiteral("Page 1"), QStringLiteral("Box|Media box"), QStringLiteral("Pages 2-3"), QStringLiteral("Box|Crop box") }));
}

void AppToolReportTest::previewTableHeads()
{
    // 484:17261 (RS7FIGMA): the head of a numeric column is right-aligned above its values, and the rest of the
    // width goes to the last text column ("Name"), so a number never stands far from its head: in every numeric
    // column the head and the value end at the same x (the rightmost dark pixel of each row of the cell)
    pdf::PDFThemeManager::getInstance()->setScheme(pdf::PDFThemeColors::Scheme::Light);
    pdf::PDFDocumentToolTable table;
    table.addColumn(QStringLiteral("box"), QStringLiteral("Box"), pdf::PDFDocumentToolTableValueType::Text);
    table.addColumn(QStringLiteral("top"), QStringLiteral("Top"), pdf::PDFDocumentToolTableValueType::Real);
    table.addRow({ QStringLiteral("Media box"), 123456.78 });
    pdf::PDFDocumentToolTableSection report;
    report.title = QStringLiteral("Report");
    report.addTable(std::move(table));

    pdf::PDFAppReportPreview preview;
    preview.setReport(report);
    preview.resize(774, preview.heightForWidth(774));
    const QImage image = preview.grab().toImage();

    // The rows of the table: the head and the first value (the card of the table is below the title)
    const QStringList blocks = preview.getBlockTexts();
    QVERIFY(!blocks.isEmpty());
    int tableTop = -1;
    for (int y = 0; y < image.height() && tableTop < 0; ++y)
    {
        // The border of the card: a full row of non-white pixels across the middle
        if (qGray(image.pixel(image.width() / 2, y)) < 245 && qGray(image.pixel(image.width() / 3, y)) < 245 && qGray(image.pixel(2 * image.width() / 3, y)) < 245)
        {
            tableTop = y;
        }
    }
    QVERIFY(tableTop >= 0);
    const int rowHeight = pdf::PDFAppReportPreview::ROW_HEIGHT;
    const auto rightmostInk = [&image](int top, int bottom) -> int
    {
        int result = -1;
        for (int y = top; y < bottom && y < image.height(); ++y)
        {
            for (int x = image.width() - 30; x >= 0; --x)
            {
                if (qGray(image.pixel(x, y)) < 160)
                {
                    result = qMax(result, x);
                    break;
                }
            }
        }
        return result;
    };
    const int headRight = rightmostInk(tableTop + 4, tableTop + rowHeight - 4);
    const int valueRight = rightmostInk(tableTop + rowHeight + 4, tableTop + 2 * rowHeight - 4);
    QVERIFY(headRight > image.width() / 2);
    QVERIFY2(qAbs(headRight - valueRight) <= 3, qPrintable(QStringLiteral("%1 %2").arg(headRight).arg(valueRight)));
}

void AppToolReportTest::previewShortColumnsStayWhole()
{
    // Two columns of long texts take the whole card: the short column (a type of a color space) is painted as in a table
    // with room, only the long ones are elided
    const auto grab = [](const QString& longText)
    {
        pdf::PDFDocumentToolTable table;
        table.addColumn(QStringLiteral("type"), QStringLiteral("Type"), pdf::PDFDocumentToolTableValueType::Text);
        table.addColumn(QStringLiteral("details"), QStringLiteral("Details"), pdf::PDFDocumentToolTableValueType::Text);
        table.addColumn(QStringLiteral("usedBy"), QStringLiteral("Used by"), pdf::PDFDocumentToolTableValueType::Text);
        table.addRow({ QStringLiteral("Print Yellow wwwww"), longText, longText });
        pdf::PDFDocumentToolTableSection report;
        report.title = QStringLiteral("Report");
        report.addTable(std::move(table));
        pdf::PDFAppReportPreview preview;
        preview.setReport(report);
        preview.resize(774, preview.heightForWidth(774));
        return preview.grab().toImage();
    };
    const QImage roomy = grab(QStringLiteral("x"));
    const QImage full = grab(QStringLiteral("a long text of words ").repeated(20));
    QCOMPARE(full.size(), roomy.size());

    // The room of the first column with its text (the card begins at 24, the padding is 12)
    const int columnWidth = QFontMetrics(pdf::PDFThemeFonts::getFont(pdf::PDFThemeFonts::Role::Small)).horizontalAdvance(QStringLiteral("Print Yellow wwwww"));
    const QRect column(0, 0, 24 + 12 + columnWidth, full.height());
    QVERIFY(column.width() > 100 && column.right() < full.width() / 2);
    QVERIFY(full.copy(column) == roomy.copy(column));
    QVERIFY(full != roomy);
}

void AppToolReportTest::previewColors_data()
{
    QTest::addColumn<bool>("isDark");
    QTest::newRow("light") << false;
    QTest::newRow("dark") << true;
}

void AppToolReportTest::previewColors()
{
    // Owner 2026-12-24: the color of an ink is a filled circle (12 pixels) with a thin line around in both themes; white
    // on the light card and black on the dark one are seen by the line; a color, which is not known, has no circle
    QFETCH(bool, isDark);
    using H = AppToolReportTestHelper;
    pdf::PDFThemeManager::getInstance()->setScheme(isDark ? pdf::PDFThemeColors::Scheme::Dark : pdf::PDFThemeColors::Scheme::Light);
    const QScopeGuard guard([]() { pdf::PDFThemeManager::getInstance()->setScheme(pdf::PDFThemeColors::Scheme::Light); });

    const auto grab = [](const pdf::PDFOutputColorItems& items)
    {
        pdf::PDFDocumentToolTable table;
        table.addColumn(QStringLiteral("color"), QStringLiteral("Color"), pdf::PDFDocumentToolTableValueType::Color);
        table.addColumn(QStringLiteral("name"), QStringLiteral("Name"), pdf::PDFDocumentToolTableValueType::DocumentText);
        table.addRow({ pdf::PDFDocumentToolTable::createColorCell(items), QStringLiteral("Ink") });
        pdf::PDFDocumentToolTableSection report;
        report.title = QStringLiteral("Report");
        report.addTable(std::move(table));
        pdf::PDFAppReportPreview preview;
        preview.setReport(report);
        preview.resize(774, preview.heightForWidth(774));
        return preview.grab().toImage();
    };

    // The inner area of a circle of 12 pixels is pi 5.5 ^ 2 = 95 pixels without its smoothed edge
    const QColor green(0x00, 0xC8, 0x12);
    const QColor blue(0x12, 0x34, 0xD6);
    const QImage two = grab({ { green, QStringLiteral("First") }, { blue, QStringLiteral("Second") } });
    QVERIFY2(H::countPixels(two, green) >= 60 && H::countPixels(two, green) <= 113, qPrintable(QString::number(H::countPixels(two, green))));
    QVERIFY2(H::countPixels(two, blue) >= 60 && H::countPixels(two, blue) <= 113, qPrintable(QString::number(H::countPixels(two, blue))));
    QCOMPARE(AppToolShellFixture::countLeakPixels(two), 0);

    // The circle of the color of the card is still a ring: in the last row, in front of the text of the cell (the card and
    // the cell have paddings of 24 and 12 pixels, the circle 12)
    const QColor card = two.pixelColor(two.width() / 2, 12);
    const QImage hidden = grab({ { card, QStringLiteral("Same") } });
    int ring = 0;
    const int rowBottom = hidden.height() - 24 - 2;
    for (int y = rowBottom - pdf::PDFAppReportPreview::ROW_HEIGHT + 4; y < rowBottom; ++y)
    {
        for (int x = 24 + 12; x < 24 + 12 + 14; ++x)
        {
            ring += hidden.pixelColor(x, y) != card ? 1 : 0;
        }
    }

    // The line is about 2 pi 5.5 = 35 pixels long; the inside stays the card
    QVERIFY2(ring >= 30 && ring <= 80, qPrintable(QString::number(ring)));
}

void AppToolReportTest::colorSpacesAndInks()
{
    // The sections Color spaces and Inks of a document with two spot inks: the values and the circles of the inks are in
    // the preview, the types of the spaces with the names of their colorants
    using H = AppToolReportTestHelper;
    ReportTestRegistration registration;
    AppToolShellFixture fixture(QSize(1440, 960));
    const QString filePath = H::writeColorDocument(QDir(fixture.folder()).filePath(QStringLiteral("Brochure.pdf")));
    QVERIFY(!filePath.isEmpty());
    pdf::PDFDocumentToolShell* shell = H::openTool(fixture, filePath);
    QVERIFY(shell);
    H::GUI* gui = H::gui(shell);
    QVERIFY(H::waitPreview(gui));
    for (const Section section : pdf::PDFDocumentReport::getSections())
    {
        H::setSection(shell, section, section == Section::ColorSpaces || section == Section::Inks);
    }
    QVERIFY(H::waitPreview(gui));
    AppToolShellFixture::settle();

    QVERIFY(gui->isSectionAvailable(Section::ColorSpaces));
    QCOMPARE(gui->getSectionRow(Section::ColorSpaces)->getDescription(), QStringLiteral("Color spaces and profiles and what uses them"));
    QCOMPARE(gui->getSectionRow(Section::Inks)->getDescription(), QStringLiteral("4 process, 2 spot"));
    const int colorSpacesTop = gui->getPreview()->getSectionTop(QStringLiteral("colorSpaces"));
    QVERIFY(colorSpacesTop > 0 && colorSpacesTop < gui->getPreview()->getSectionTop(QStringLiteral("inks")));

    // The preview paints the values: one row for each of the spaces painted with (Separation twice, DeviceN, ICC, CMYK, Lab)
    const QJsonArray spaces = gui->getPreviewData().value(QStringLiteral("colorSpaces")).toObject().value(QStringLiteral("spaces")).toArray();
    QStringList types;
    for (const QJsonValue& space : spaces)
    {
        types << space.toObject().value(QStringLiteral("type")).toString();
    }
    types.sort();
    QCOMPARE(types, QStringList({ "deviceCMYK", "deviceN", "iccBased", "lab", "separation", "separation" }));

    // The yellow of the process ink and of the spot ink, a circle each (and those of the colorants)
    const QImage image = gui->getPreview()->grab().toImage();
    QVERIFY(H::countPixels(image, QColor(Qt::yellow)) >= 60);
    fixture.screenshot(QStringLiteral("report-colors-light"));
    pdf::PDFThemeManager::getInstance()->setScheme(pdf::PDFThemeColors::Scheme::Dark);
    AppToolShellFixture::settle();
    fixture.screenshot(QStringLiteral("report-colors-dark"));
    pdf::PDFThemeManager::getInstance()->setScheme(pdf::PDFThemeColors::Scheme::Light);
    AppToolShellFixture::settle();
}

void AppToolReportTest::pdfReportOpensInTab()
{
    // The format PDF (owner 2026-12-24): the file has the extension pdf, "Open the report in a new tab" opens it in PDF4QT
    // as the report of Compare Documents and not in a program of the system
    using H = AppToolReportTestHelper;
    ReportTestRegistration registration;
    AppToolShellFixture fixture;
    pdf::PDFDocumentToolShell* shell = H::openTool(fixture);
    QVERIFY(shell);
    H::GUI* gui = H::gui(shell);
    QVERIFY(H::waitPreview(gui));
    shell->getModel()->setValue(QString::fromLatin1(pdf::PDFDocumentToolReport::PARAMETER_FORMAT), QStringLiteral("pdf"));
    AppToolShellFixture::settle();
    QCOMPARE(gui->getFormatMenu()->getButton()->text(), QStringLiteral("PDF"));
    QCOMPARE(H::values(gui->getOutputRows())[1], QStringLiteral("Format=PDF"));

    shell->getToolbar()->getConfirmButton()->click();
    QVERIFY(AppToolShellFixture::waitFor([shell]() { return shell->getResultDialog() != nullptr; }));
    AppToolShellFixture::settle();
    QPointer<pdf::PDFAppToolResultDialog> dialog = shell->getResultDialog();
    QCOMPARE(dialog->getFileNameField()->text(), QStringLiteral("Project_Report - report.pdf"));
    QCOMPARE(dialog->getOpenCheckBox()->text(), QStringLiteral("Open the report in a new tab"));
    AppToolShellFixture::screenshotDialog(dialog, QStringLiteral("report-pdf-dialog"));
    dialog->getOpenCheckBox()->setChecked(true);
    QCOMPARE(fixture.window->getDocumentTabs().size(), qsizetype(1));
    dialog->confirm();
    QVERIFY(AppToolShellFixture::waitFor([&fixture]() { return fixture.window->getDocumentTabs().size() == 2; }));
    pdf::PDFAppDocument* report = fixture.window->getDocumentTabs().back()->getDocument();
    QVERIFY(AppToolShellFixture::waitFor([report]() { return report->isReady(); }));
    QCOMPARE(QFileInfo(report->getFilePath()).fileName(), QStringLiteral("Project_Report - report.pdf"));
    QVERIFY(report->getDocument()->getCatalog()->getOutlineRootPtr());
    QVERIFY(ReportTestRegistration::s_openedFiles.isEmpty());
    AppToolShellFixture::settle();
    if (!qEnvironmentVariableIsEmpty("PDF4QT_APP_SCREENSHOTS"))
    {
        // The page of the picture is drawn by another thread
        AppToolShellFixture::waitFor([]() { return false; }, 2000);
        fixture.screenshot(QStringLiteral("report-pdf-tab"));
    }
}

void AppToolReportTest::savedReportSaysWhatThePreviewDoes_data()
{
    QTest::addColumn<QString>("format");
    QTest::addColumn<bool>("isGerman");
    for (const char* format : { "text", "html", "pdf", "xml" })
    {
        QTest::addRow("%s", format) << QString::fromLatin1(format) << false;
    }
    QTest::newRow("html by the language of the application") << QStringLiteral("html") << true;
}

void AppToolReportTest::savedReportSaysWhatThePreviewDoes()
{
    // Owner O17 and 2026-12-24: the dates and the numbers of a report to read are in the language of the application, in
    // the preview and in the saved file - "Mar 5, 2026, 14:05", "3,456 bytes" (German "3.456") -, also the date in the
    // head of the PDF. XML is for programs: ISO 8601 and digits. The locale of the system (Czech) is in none of them
    QFETCH(QString, format);
    QFETCH(bool, isGerman);
    using H = AppToolReportTestHelper;
    pdftest::AppSystemLocaleGuard localeGuard(pdftest::AppSystemLocaleGuard::czech());
    ReportTestRegistration registration;
    AppToolShellFixture fixture;

    // The context of the fixture sets the language of its settings
    pdf::PDFAppLocale::setUiLocale(isGerman ? QLocale(QLocale::German, QLocale::Germany) : pdf::PDFAppLocale::getDefaultUiLocale());
    const QString filePath = H::writeColorDocument(QDir(fixture.folder()).filePath(QStringLiteral("Brochure.pdf")));
    pdf::PDFDocumentToolShell* shell = H::openTool(fixture, filePath);
    QVERIFY(shell);
    H::GUI* gui = H::gui(shell);
    QVERIFY(H::waitPreview(gui));
    shell->getModel()->setValue(QString::fromLatin1(pdf::PDFDocumentToolReport::PARAMETER_FORMAT), format);
    QVERIFY(H::waitPreview(gui));
    AppToolShellFixture::settle();

    const qint64 size = QFileInfo(filePath).size();
    QVERIFY(size > 1000 && size < 1000000);
    const QString groupedSize = QStringLiteral("%1%2%3 bytes").arg(size / 1000).arg(isGerman ? QLatin1Char('.') : QLatin1Char(',')).arg(size % 1000, 3, 10, QLatin1Char('0'));
    const QString date = isGerman ? QStringLiteral("5, 2026, 14:05") : QStringLiteral("Mar 5, 2026, 14:05");
    const QString preview = gui->getPreview()->getBlockTexts().join(QLatin1Char('\n'));
    QVERIFY2(preview.contains(groupedSize) && preview.contains(date), qPrintable(preview));

    const QDate today = QDate::currentDate();
    shell->getToolbar()->getConfirmButton()->click();
    QVERIFY(AppToolShellFixture::waitFor([shell]() { return shell->getResultDialog() != nullptr; }));
    AppToolShellFixture::settle();
    QPointer<pdf::PDFAppToolResultDialog> dialog = shell->getResultDialog();
    const QString reportPath = QDir(fixture.folder()).filePath(dialog->getFileNameField()->text());
    dialog->getOpenCheckBox()->setChecked(false);
    dialog->confirm();
    QVERIFY(AppToolShellFixture::waitFor([&dialog]() { return dialog.isNull(); }));

    QFile file(reportPath);
    QVERIFY2(file.open(QIODevice::ReadOnly), qPrintable(reportPath));
    QString report = QString::fromUtf8(file.readAll());
    if (format == QStringLiteral("pdf"))
    {
        file.seek(0);
        pdf::PDFDocumentReader reader(nullptr, nullptr, false, false);
        const pdf::PDFDocument document = reader.readFromBuffer(file.readAll());
        QCOMPARE(reader.getReadingResult(), pdf::PDFDocumentReader::Result::OK);
        report.clear();
        const pdf::PDFDocumentTextFlow textFlow = pdf::PDFDocumentTextFlowFactory().create(&document, pdf::PDFDocumentTextFlowFactory::Algorithm::Layout);
        for (const pdf::PDFDocumentTextFlow::Item& item : textFlow.getItems())
        {
            report += item.text + QLatin1Char('\n');
        }

        // The head of the document (the day of the run, or the next one at midnight)
        const QLocale english(QLocale::English, QLocale::UnitedStates);
        QVERIFY2(report.contains(QStringLiteral("Created ") + english.toString(today, QStringLiteral("MMM d, yyyy"))) ||
                 report.contains(QStringLiteral("Created ") + english.toString(today.addDays(1), QStringLiteral("MMM d, yyyy"))), qPrintable(report));
    }

    if (format == QStringLiteral("xml"))
    {
        QVERIFY2(report.contains(QStringLiteral("2026-03-05T14:05:00")) && report.contains(QStringLiteral("%1 bytes").arg(size)), qPrintable(report));
        QVERIFY(!report.contains(date) && !report.contains(groupedSize));
    }
    else
    {
        QVERIFY2(report.contains(groupedSize) && report.contains(date), qPrintable(report));
        QVERIFY(!report.contains(QStringLiteral("%1 bytes").arg(size)));
    }
}

void AppToolReportTest::previewOfRepairedDocument()
{
    // FD-7: the report of a file repaired when it was opened says so; the preview has the row as the saved file has it
    // (the run knows it from the document)
    using H = AppToolReportTestHelper;
    ReportTestRegistration registration;
    AppToolShellFixture fixture;
    const QString source = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Whole.pdf"), 2);
    pdf::PDFDocumentToolShell* shell = H::openTool(fixture, pdftest::AppDocumentSamples::damagedCopy(source, QStringLiteral("Damaged.pdf")));
    QVERIFY(shell);
    QVERIFY(fixture.window->getDocumentTabs().front()->getDocument()->getRestoration() != pdf::PDFAppDocumentRestoration::None);
    H::GUI* gui = H::gui(shell);
    QVERIFY(H::waitPreview(gui));
    AppToolShellFixture::settle();
    const QString preview = gui->getPreview()->getBlockTexts().join(QLatin1Char('\n'));
    QVERIFY2(preview.contains(QStringLiteral("Repaired when opened|Yes")) && preview.contains(QStringLiteral("File name|Damaged.pdf")), qPrintable(preview));
}

void AppToolReportTest::previewCutCells_data()
{
    QTest::addColumn<bool>("isRightToLeft");
    QTest::newRow("left to right") << false;
    QTest::newRow("right to left") << true;
}

void AppToolReportTest::previewCutCells()
{
    // 2026-12-24: a cell without a room for its colors shows the whole ones and the number of the others, never a circle
    // without its name; the tooltip and the accessible value have all of them. In a table with a room nothing is cut
    QFETCH(bool, isRightToLeft);
    using H = AppToolReportTestHelper;
    const QColor green(0x00, 0xC8, 0x12);
    const QColor blue(0x12, 0x34, 0xD6);
    const QString details = QStringLiteral("a long text of the details ").repeated(12).trimmed();
    pdf::PDFDocumentToolTable table;
    table.addColumn(QStringLiteral("type"), QStringLiteral("Type"), pdf::PDFDocumentToolTableValueType::Text);
    table.addColumn(QStringLiteral("details"), QStringLiteral("Details"), pdf::PDFDocumentToolTableValueType::DocumentText);
    table.addColumn(QStringLiteral("colorants"), QStringLiteral("Colorants"), pdf::PDFDocumentToolTableValueType::Color);
    table.addRow({ QStringLiteral("DeviceN"), details, pdf::PDFDocumentToolTable::createColorCell({ { green, QStringLiteral("Print Green") }, { blue, QStringLiteral("Print Blue") } }) });
    pdf::PDFDocumentToolTableSection report;
    report.title = QStringLiteral("Report");
    report.addTable(std::move(table));

    pdf::PDFAppReportPreview preview;
    preview.setLayoutDirection(isRightToLeft ? Qt::RightToLeft : Qt::LeftToRight);
    preview.setReport(report);

    // The last row; the last column ends 24 + 12 pixels before the end of the card
    const auto grab = [&preview](int width)
    {
        preview.resize(width, preview.heightForWidth(width));
        return preview.grab().toImage();
    };
    const auto place = [&preview, isRightToLeft](int fromLeft) { return QPoint(isRightToLeft ? preview.width() - 1 - fromLeft : fromLeft, preview.height() - 24 - pdf::PDFAppReportPreview::ROW_HEIGHT / 2); };
    const QImage narrow = grab(640);
    QVERIFY(H::countPixels(narrow, green) >= 60);
    QCOMPARE(H::countPixels(narrow, blue), 0);

    // The whole texts of the cut cells
    const pdf::PDFAppReportPreview::CutCell colorants = preview.getCutCellAt(place(640 - 24 - 12 - 20));
    QCOMPARE(colorants.title, QStringLiteral("Colorants"));
    QCOMPARE(colorants.text, QStringLiteral("Print Green (#00C812), Print Blue (#1234D6)"));
    const pdf::PDFAppReportPreview::CutCell longText = preview.getCutCellAt(place(200));
    QCOMPARE(longText.title, QStringLiteral("Details"));
    QCOMPARE(longText.text, details);
    QVERIFY(preview.getCutCellAt(place(24 + 12 + 5)).title.isEmpty());
    QVERIFY(preview.getCutCellAt(QPoint(2, 2)).title.isEmpty());

    // The number "+1" is drawn behind the circle and the name of the first color (6 pixels are between them)
    int circleEnd = -1;
    for (int x = 0; x < narrow.width(); ++x)
    {
        for (int y = 0; y < narrow.height(); ++y)
        {
            const int fromLeft = isRightToLeft ? narrow.width() - 1 - x : x;
            circleEnd = narrow.pixelColor(x, y).rgb() == green.rgb() ? qMax(circleEnd, fromLeft) : circleEnd;
        }
    }
    const int nameWidth = QFontMetrics(pdf::PDFThemeFonts::getFont(pdf::PDFThemeFonts::Role::Small)).horizontalAdvance(QStringLiteral("Print Green (#00C812)"));
    const QRgb card = narrow.pixelColor(place(24 + 6)).rgb();
    int ink = 0;
    for (int fromLeft = circleEnd + 6 + nameWidth + 6; fromLeft < 640 - 24 - 6; ++fromLeft)
    {
        for (int y = -8; y <= 8; ++y)
        {
            ink += narrow.pixelColor(place(fromLeft) + QPoint(0, y)).rgb() != card ? 1 : 0;
        }
    }
    QVERIFY2(circleEnd > 0 && ink > 10, qPrintable(QStringLiteral("%1 %2").arg(circleEnd).arg(ink)));

    // The tooltip of the widget
    QHelpEvent help(QEvent::ToolTip, place(640 - 24 - 12 - 20), preview.mapToGlobal(place(640 - 24 - 12 - 20)));
    QVERIFY(QCoreApplication::sendEvent(&preview, &help));
    QCOMPARE(pdf::PDFToolTip::getTitle(), QStringLiteral("Colorants"));
    pdf::PDFToolTip::hideText();

    // A screen reader reads the whole cells with their columns
    QAccessibleInterface* accessible = QAccessible::queryAccessibleInterface(&preview);
    QVERIFY(accessible);
    QCOMPARE(accessible->role(), QAccessible::Document);
    QCOMPARE(accessible->text(QAccessible::Value), QStringLiteral("Report\nType: DeviceN; Details: %1; Colorants: Print Green (#00C812), Print Blue (#1234D6)").arg(details));

    // With a room both colors are drawn and nothing is cut
    const QImage wide = grab(3000);
    QVERIFY(H::countPixels(wide, green) >= 60 && H::countPixels(wide, blue) >= 60);
    for (int x = 0; x < wide.width(); x += 10)
    {
        QVERIFY(preview.getCutCellAt(place(x)).title.isEmpty());
        QVERIFY(preview.getCutCellAt(place(x) - QPoint(0, pdf::PDFAppReportPreview::ROW_HEIGHT)).title.isEmpty());
    }

    // A title of a column wider than its values is whole, too, as long as the card has a room
    pdf::PDFDocumentToolTable titles;
    for (const char* title : { "Components", "No.", "Pages", "Bottom (page units)" })
    {
        titles.addColumn(QString::fromLatin1(title), QString::fromLatin1(title), pdf::PDFDocumentToolTableValueType::Integer);
    }
    titles.addRow({ qint64(1), qint64(2), qint64(3), qint64(4) });
    pdf::PDFDocumentToolTableSection titleReport;
    titleReport.addTable(std::move(titles));
    preview.setReport(titleReport);
    grab(774);
    for (int x = 0; x < 774; x += 5)
    {
        QVERIFY2(preview.getCutCellAt(place(x) - QPoint(0, pdf::PDFAppReportPreview::ROW_HEIGHT)).title.isEmpty(), qPrintable(QString::number(x)));
    }
}

void AppToolReportTest::xmlPreviewStopsWithItsJob()
{
    // 484:18196 "Preview of the first lines"; RS7APP L5: the XML preview is one job, which a closed preview or a
    // change of the options cancels - the export stops at once with it (it ran on to the end of a huge file, the
    // cancellation of the job did not reach the export, only the full preview did)
    pdf::PDFDocumentBuilder builder;
    builder.appendPage(QRectF(0, 0, 595, 842));
    const pdf::PDFDocument document = builder.build();
    const pdf::PDFDocumentXmlExport::Options options;

    const QString preview = pdf::PDFAppToolGUIReport::createXmlPreview(&document, options, nullptr);
    QVERIFY(preview.contains(QStringLiteral("<trailer")));
    QVERIFY(preview.contains(QStringLiteral("<pdfobject")));

    // The job canceled (the preview closed, other options): no object is written any more
    pdf::PDFAppCancelFlag job;
    job.cancel();
    const QString canceled = pdf::PDFAppToolGUIReport::createXmlPreview(&document, options, &job);
    QVERIFY(!canceled.contains(QStringLiteral("<pdfobject")));
}

void AppToolReportTest::screenshots()
{
    // PDF4QT_APP_SCREENSHOTS=<folder> (review RS7FIGMA): the states of Document Report under the ids of their frames
    // (484:15472 … 484:20937) in both themes, at 1x / 2x and right-to-left, for the comparison with Figma; no pixel
    // of the leak color in any of them (Fluent)
    if (qEnvironmentVariableIsEmpty("PDF4QT_APP_SCREENSHOTS"))
    {
        QSKIP("PDF4QT_APP_SCREENSHOTS is not set");
    }

    using H = AppToolReportTestHelper;
    using Tool = pdf::PDFDocumentToolReport;
    for (const char* variant : { "light", "dark", "rtl" })
    {
        const QString variantName = QString::fromLatin1(variant);
        const QString suffix = variantName == QStringLiteral("light") ? QString() : QStringLiteral("-") + variantName;
        QApplication::setLayoutDirection(variantName == QStringLiteral("rtl") ? Qt::RightToLeft : Qt::LeftToRight);
        const QScopeGuard guard([]() { QApplication::setLayoutDirection(Qt::LeftToRight); pdf::PDFThemeManager::getInstance()->setScheme(pdf::PDFThemeColors::Scheme::Light); });

        ReportTestRegistration registration;
        AppToolShellFixture fixture(QSize(1440, 960));
        pdf::PDFThemeManager::getInstance()->setScheme(variantName == QStringLiteral("dark") ? pdf::PDFThemeColors::Scheme::Dark : pdf::PDFThemeColors::Scheme::Light);
        AppToolShellFixture::settle();
        QStringList leaks;
        const auto shot = [&fixture, &suffix, &leaks](const QString& frame)
        {
            AppToolShellFixture::settle();
            if (AppToolShellFixture::countLeakPixels(fixture.screenshot(frame + suffix)) > 0)
            {
                leaks << frame + suffix;
            }
        };
        const auto openMenu = [&shot](QToolButton* button, const QString& frame)
        {
            QVERIFY(button);
            QTest::mouseClick(button, Qt::LeftButton);
            AppToolShellFixture::settle();
            shot(frame);
            if (QWidget* popup = QApplication::activePopupWidget())
            {
                popup->close();
            }
            AppToolShellFixture::settle();
        };

        pdf::PDFDocumentToolShell* shell = H::openTool(fixture);
        QVERIFY(shell);
        H::GUI* gui = H::gui(shell);
        QVERIFY(H::waitPreview(gui));
        shot(QStringLiteral("484-15472"));
        openMenu(gui->getKindMenu()->getButton(), QStringLiteral("484-15916"));
        openMenu(gui->getFormatMenu()->getButton(), QStringLiteral("497-20544"));
        openMenu(gui->getDateMenu()->getButton(), QStringLiteral("484-16401"));

        H::setSection(shell, Section::Fonts, true);
        QVERIFY(H::waitPreview(gui));
        shot(QStringLiteral("497-22345"));
        H::setSection(shell, Section::Fonts, false);

        gui->getPageSelection()->setMode(pdf::PDFPageSelection::Mode::Range);
        gui->getPageSelection()->setRange(QStringLiteral("3-1"));
        shot(QStringLiteral("484-20021"));
        gui->getPageSelection()->setRange(QString());
        gui->getPageSelection()->setMode(pdf::PDFPageSelection::Mode::All);

        // 484:18811: the dialog of the report
        QVERIFY(H::waitPreview(gui));
        shell->getToolbar()->getConfirmButton()->click();
        QVERIFY(AppToolShellFixture::waitFor([shell]() { return shell->getResultDialog() != nullptr; }));
        shot(QStringLiteral("484-18811"));
        AppToolShellFixture::screenshotDialog(shell->getResultDialog(), QStringLiteral("484-18811-dialog") + suffix);
        shell->getResultDialog()->reject();
        AppToolShellFixture::settle();

        shell->getModel()->setValue(QString::fromLatin1(Tool::PARAMETER_KIND), QString::fromLatin1(Tool::KIND_STRUCTURE_XML));
        AppToolShellFixture::settle();
        QVERIFY(H::waitPreview(gui));
        shot(QStringLiteral("484-18196"));
        shell->getModel()->setValue(QString::fromLatin1(Tool::PARAMETER_KIND), QString::fromLatin1(Tool::KIND_REPORT));

        for (const Section section : pdf::PDFDocumentReport::getSections())
        {
            H::setSection(shell, section, false);
        }
        shot(QStringLiteral("484-20937"));

        fixture.closeMessageBoxes();
        QVERIFY2(leaks.isEmpty(), qPrintable(leaks.join(QStringLiteral(", "))));
    }
}

QTEST_MAIN(AppToolReportTest)

#include "tst_apptoolreporttest.moc"
