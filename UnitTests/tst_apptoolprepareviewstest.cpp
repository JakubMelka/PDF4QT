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

// The views of Prepare Scanned Pages (joint stage O5 + O6 + O8, package PREPVIEWS): the table view (frame
// convert-prepare-scans-table, r1.2), the result view (-result, r1.3), the question of the pages with a text layer
// from PDF4QT (-ocr-layer, r1.7) and the result facts (-done, r1.8) - each piece alone against a scripted session
// (prepareviewstestsession.h). The expected texts are those of the frames (GUI_overhaul/ocr_tool/navrh.md 2.12) and
// of the contract of PDFScanPreparationSession; the numbers are those of the interface locale (English, United
// States). No row reads a file or the network.

#include "prepareviewstestsession.h"

#include "pdfappdocumentdialogs.h"
#include "pdfapplocale.h"
#include "pdfappplaintext.h"
#include "pdfapppreparefacts.h"
#include "pdfapppreparelayer.h"
#include "pdfappprepareresult.h"
#include "pdfapppreparetable.h"
#include "pdfapptoolresultdialog.h"
#include "pdfapptoolresultwriter.h"
#include "pdfdeferreddeletion.h"
#include "pdfdocmdppermissions.h"
#include "pdfdocumenttool_preparescans.h"
#include "pdfscanpreparationsession.h"

#include <QtTest>
#include <QHeaderView>
#include <QJsonArray>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <optional>
#include <utility>

using pdf::PDFAppPrepareTableModel;

class AppToolPrepareViewsTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void init();
    void cleanup();

    // The table view (r1.2)
    void tableTextsOfTheFrame();
    void tableAsksOnlyVisibleRows();
    void tableRepaintsOneRowPerChange();
    void tableSortsStably();
    void tableChangedRowKeepsPlaceUntilSort();
    void tableEditsAppliedSkewByKeyboard();
    void tableRefusesValueWithReason();
    void tableRevisionDuringEditWritesNothing();
    void tableCurrentPageFromEventLoop();
    void tableSortsByKeyboard();

    // The result view (r1.3)
    void resultShowsTheOutputPages();
    void resultDropsLateAnswers();
    void resultShowsTheReasonOfARefusal();
    void resultAsksAgainFromEventLoop();
    void resultRequestSizeIsBounded();
    void resultHiddenOrRetiredCancels();

    // The question r1.7
    void layerWithoutPagesAnswersSkipLater();
    void layerTextsAndButtonsOfTheFrame();
    void layerAnswers_data();
    void layerAnswers();
    void layerRevisionClosesWithCancel();
    void layerPageListIsBounded();

    // The result facts r1.8
    void factsOfTheFrame();
    void factsSkipTakesSkippedPagesOut();
    void factsFillTheResultDialog();

    // FX13c: the facts of the run of the core (R13c-5), the result view of a page with a text layer (R13a-14 a)
    void factsOfTheRun();
    void resultSaysTheLayerPage();

    // FX13d: the sentence of the detection in the column Warnings (R13a-14 b, c); the notes of r1.8 that the shared
    // result dialog tells itself
    void tableTellsTheDetectionNote();
    void runNotesLeaveTheCertificationToTheDialog();

    // The orders of the deletion
    void deletionTableWhileEditing();
    void deletionResultWhileAwaiting();
    void deletionQuestionOpen();
    void deletionInsideSessionSignals();
    void deletionSessionFirst();

private:
    /// The ten pages of the frame r1.2
    static void setFramePages(PrepareViewsTestSession* session);

    /// The pages of the rows of the model in their order
    static std::vector<pdf::PDFInteger> getOrder(const PDFAppPrepareTableModel* model);

    /// Retires \p object and deletes the retired objects (loop level 0 of a test)
    static void retireAndFlush(QObject* object);

    /// The plain event loop a few times (QTest::qWait would deliver the deferred deletions itself)
    static void processEvents(int count = 4);

    /// Whether a label of \p widget shows \p text
    static bool hasLabel(const QWidget* widget, const QString& text);
};

void AppToolPrepareViewsTest::initTestCase()
{
    // The numbers of the texts are those of the user interface (English, United States), not of the system
    pdf::PDFAppLocale::setUiLocale(pdf::PDFAppLocale::getDefaultUiLocale());
    pdf::PDFDeferredDeletion::setSynchronousDeletionReported(true);
}

void AppToolPrepareViewsTest::init()
{
    pdf::PDFDeferredDeletion::resetSynchronousDeletionCount();
}

void AppToolPrepareViewsTest::cleanup()
{
    // Every piece is closed by retire; a retirable deleted synchronously is a defect
    QCOMPARE(pdf::PDFDeferredDeletion::getSynchronousDeletionCount(), qint64(0));
}

void AppToolPrepareViewsTest::setFramePages(PrepareViewsTestSession* session)
{
    using Settings = pdf::PDFScanPreparationPageSettings;
    session->setPages(10);

    // Page, class, detected skew, applied skew (on / off), split, crop, warnings - the rows of r1.2
    struct Row
    {
        bool isScan;
        pdf::PDFOCRPageContentClass contentClass;
        double detected;
        bool isDeskewOn;
        double applied;
        Settings::SplitMode split;
        Settings::CropMode crop;
        quint32 warnings;
    };
    const Row rows[10] = {
        { true, pdf::PDFOCRPageContentClass::Image, 1.21, true, 1.20, Settings::SplitMode::None, Settings::CropMode::Automatic, 0 },
        { true, pdf::PDFOCRPageContentClass::Image, 0.05, false, 0.0, Settings::SplitMode::None, Settings::CropMode::Automatic, 0 },
        { true, pdf::PDFOCRPageContentClass::Image, 1.84, true, 1.80, Settings::SplitMode::None, Settings::CropMode::Automatic, quint32(pdf::PDFScanPreparationWarning::AnnotationsNotRotated) },
        { true, pdf::PDFOCRPageContentClass::Image, 0.10, false, 0.0, Settings::SplitMode::SideBySide, Settings::CropMode::Automatic, 0 },
        { true, pdf::PDFOCRPageContentClass::Image, 0.42, true, 0.40, Settings::SplitMode::None, Settings::CropMode::Automatic, 0 },
        { true, pdf::PDFOCRPageContentClass::Image, 0.08, false, 0.0, Settings::SplitMode::SideBySide, Settings::CropMode::Automatic, 0 },
        { false, pdf::PDFOCRPageContentClass::VisibleText, 2.10, true, 2.10, Settings::SplitMode::None, Settings::CropMode::Manual, quint32(pdf::PDFScanPreparationWarning::OwnTextLayer) },
        { true, pdf::PDFOCRPageContentClass::Image, 0.00, false, 0.0, Settings::SplitMode::None, Settings::CropMode::Automatic, 0 },
        { false, pdf::PDFOCRPageContentClass::Empty, 0.0, false, 0.0, Settings::SplitMode::None, Settings::CropMode::None, 0 },
        { true, pdf::PDFOCRPageContentClass::Image, 0.94, true, 0.90, Settings::SplitMode::None, Settings::CropMode::Automatic, 0 },
    };
    for (size_t i = 0; i < 10; ++i)
    {
        pdf::PDFScanPreparationPageFacts& facts = session->facts[i];
        facts.isDetected = true;
        facts.isScan = rows[i].isScan;
        facts.contentClass = rows[i].contentClass;
        facts.detectedSkew = rows[i].detected;
        facts.warnings = rows[i].warnings;
        Settings& settings = session->settings[i];
        settings.isDeskewOn = rows[i].isDeskewOn;
        settings.deskewAngle = rows[i].applied;
        settings.splitMode = rows[i].split;
        settings.cropMode = rows[i].crop;
    }
}

std::vector<pdf::PDFInteger> AppToolPrepareViewsTest::getOrder(const PDFAppPrepareTableModel* model)
{
    std::vector<pdf::PDFInteger> order;
    for (int row = 0; row < model->rowCount(); ++row)
    {
        order.push_back(model->getPage(row));
    }
    return order;
}

void AppToolPrepareViewsTest::retireAndFlush(QObject* object)
{
    pdf::PDFDeferredDeletion::retire(object);
    pdf::PDFDeferredDeletion::flush();
}

void AppToolPrepareViewsTest::processEvents(int count)
{
    for (int i = 0; i < count; ++i)
    {
        QCoreApplication::processEvents();
    }
}

bool AppToolPrepareViewsTest::hasLabel(const QWidget* widget, const QString& text)
{
    for (const QLabel* label : widget->findChildren<QLabel*>())
    {
        if (label->text() == text)
        {
            return true;
        }
    }
    return false;
}

// ------------------------------------------------------------------------------------------------- the table view

void AppToolPrepareViewsTest::tableTextsOfTheFrame()
{
    PrepareViewsTestSession session(nullptr);
    setFramePages(&session);
    pdf::PDFAppPrepareTableView* view = new pdf::PDFAppPrepareTableView(&session, nullptr);
    PDFAppPrepareTableModel* model = view->getModel();

    // The columns of r1.2
    const QStringList titles = { QStringLiteral("Page"), QStringLiteral("Class"), QStringLiteral("Detected skew"), QStringLiteral("Applied skew"),
                                 QStringLiteral("Split"), QStringLiteral("Crop"), QStringLiteral("Warnings") };
    QCOMPARE(model->columnCount(), int(titles.size()));
    for (int column = 0; column < model->columnCount(); ++column)
    {
        QCOMPARE(model->headerData(column, Qt::Horizontal).toString(), titles[column]);
    }

    // The rows of r1.2 ("Page 1" scan 1.21° 1.20° no auto; ...; "Page 9" other – – no none)
    const QStringList expected[] = {
        { QStringLiteral("Page 1"), QStringLiteral("scan"), QStringLiteral("1.21°"), QStringLiteral("1.20°"), QStringLiteral("no"), QStringLiteral("auto"), QString() },
        { QStringLiteral("Page 2"), QStringLiteral("scan"), QStringLiteral("0.05°"), QStringLiteral("–"), QStringLiteral("no"), QStringLiteral("auto"), QString() },
        { QStringLiteral("Page 3"), QStringLiteral("scan"), QStringLiteral("1.84°"), QStringLiteral("1.80°"), QStringLiteral("no"), QStringLiteral("auto"), QStringLiteral("Annotations are not rotated") },
        { QStringLiteral("Page 4"), QStringLiteral("scan"), QStringLiteral("0.10°"), QStringLiteral("–"), QStringLiteral("side by side"), QStringLiteral("auto"), QString() },
        { QStringLiteral("Page 5"), QStringLiteral("scan"), QStringLiteral("0.42°"), QStringLiteral("0.40°"), QStringLiteral("no"), QStringLiteral("auto"), QString() },
        { QStringLiteral("Page 6"), QStringLiteral("scan"), QStringLiteral("0.08°"), QStringLiteral("–"), QStringLiteral("side by side"), QStringLiteral("auto"), QString() },
        { QStringLiteral("Page 7"), QStringLiteral("text"), QStringLiteral("2.10°"), QStringLiteral("2.10°"), QStringLiteral("no"), QStringLiteral("manual"), QStringLiteral("Text layer from PDF4QT") },
        { QStringLiteral("Page 8"), QStringLiteral("scan"), QStringLiteral("0.00°"), QStringLiteral("–"), QStringLiteral("no"), QStringLiteral("auto"), QString() },
        { QStringLiteral("Page 9"), QStringLiteral("other"), QStringLiteral("–"), QStringLiteral("–"), QStringLiteral("no"), QStringLiteral("none"), QString() },
        { QStringLiteral("Page 10"), QStringLiteral("scan"), QStringLiteral("0.94°"), QStringLiteral("0.90°"), QStringLiteral("no"), QStringLiteral("auto"), QString() },
    };
    QCOMPARE(model->rowCount(), 10);
    for (int row = 0; row < 10; ++row)
    {
        for (int column = 0; column < model->columnCount(); ++column)
        {
            QCOMPARE(model->data(model->index(row, column)).toString(), expected[row][column]);
        }
    }

    // A page before the detection has "–" as its class and its skew
    session.facts[0].isDetected = false;
    QCOMPARE(model->data(model->index(0, PDFAppPrepareTableModel::ClassColumn)).toString(), QStringLiteral("–"));
    QCOMPARE(model->data(model->index(0, PDFAppPrepareTableModel::DetectedSkewColumn)).toString(), QStringLiteral("–"));

    // Only the applied skew is editable; the note and the status of r1.2 (the rows in the order of the pages)
    QVERIFY(model->flags(model->index(2, PDFAppPrepareTableModel::AppliedSkewColumn)).testFlag(Qt::ItemIsEditable));
    QVERIFY(!model->flags(model->index(2, PDFAppPrepareTableModel::DetectedSkewColumn)).testFlag(Qt::ItemIsEditable));
    QCOMPARE(pdf::PDFAppPrepareTableView::getNoteText(), QStringLiteral("Sort by any column; the applied skew can be edited in the table. Checked pages share the settings via Copy to checked."));
    QCOMPARE(view->getStatusText(), QStringLiteral("Table view · sorted by page"));

    // A text of a warning is plain text: several of them in the order of the enumeration
    QCOMPARE(PDFAppPrepareTableModel::getWarningsText(quint32(pdf::PDFScanPreparationWarning::AnnotationsNotRotated) | quint32(pdf::PDFScanPreparationWarning::OwnTextLayer)),
             QStringLiteral("Text layer from PDF4QT; Annotations are not rotated"));
    retireAndFlush(view);
}

void AppToolPrepareViewsTest::tableAsksOnlyVisibleRows()
{
    // A document of 2 000 pages: the view asks the session for its visible rows only
    PrepareViewsTestSession session(nullptr);
    session.setPages(2000);
    pdf::PDFAppPrepareTableView* view = new pdf::PDFAppPrepareTableView(&session, nullptr);
    view->resize(700, 400);
    view->show();
    processEvents();
    QCOMPARE(view->getModel()->rowCount(), 2000);
    QVERIFY(!session.askedPages.empty());
    QVERIFY2(session.askedPages.size() <= 64, qPrintable(QString::number(session.askedPages.size())));
    QVERIFY(*session.askedPages.rbegin() < 64);

    // Scrolled to the end: the last rows are asked, still not the whole document
    session.askedPages.clear();
    view->getTree()->scrollToBottom();
    processEvents();
    QVERIFY(session.askedPages.count(1999));
    QVERIFY2(session.askedPages.size() <= 64, qPrintable(QString::number(session.askedPages.size())));
    QVERIFY(std::count_if(session.askedPages.begin(), session.askedPages.end(), [](pdf::PDFInteger page) { return page < 1900; }) <= 1);   // the first row may give the row height
    retireAndFlush(view);
}

void AppToolPrepareViewsTest::tableRepaintsOneRowPerChange()
{
    // The model alone (a view of it reads what it paints)
    PrepareViewsTestSession session(nullptr);
    session.setPages(2000);
    std::unique_ptr<PDFAppPrepareTableModel> modelHolder = std::make_unique<PDFAppPrepareTableModel>(&session, nullptr);
    PDFAppPrepareTableModel* model = modelHolder.get();
    model->sort(PDFAppPrepareTableModel::PageColumn, Qt::DescendingOrder);
    QCOMPARE(model->getRow(1234), 2000 - 1 - 1234);
    const int sorts = model->getSortCount();
    QSignalSpy changed(model, &QAbstractItemModel::dataChanged);

    // pageChanged: one dataChanged of the row of the page; the change reads no page and sorts nothing
    session.askedPages.clear();
    const int reads = session.factsReads + session.settingsReads;
    Q_EMIT session.pageChanged(1234);
    QCOMPARE(changed.count(), 1);
    QCOMPARE(changed.at(0).at(0).value<QModelIndex>().row(), model->getRow(1234));
    QCOMPARE(changed.at(0).at(1).value<QModelIndex>().row(), model->getRow(1234));
    QCOMPARE(changed.at(0).at(0).value<QModelIndex>().column(), 0);
    QCOMPARE(changed.at(0).at(1).value<QModelIndex>().column(), PDFAppPrepareTableModel::ColumnCount - 1);
    QCOMPARE(session.factsReads + session.settingsReads, reads);
    QCOMPARE(model->getSortCount(), sorts);

    // A page the document does not have: nothing
    Q_EMIT session.pageChanged(5000);
    QCOMPARE(changed.count(), 1);

    // pagesChanged: one dataChanged of all rows, still no read
    Q_EMIT session.pagesChanged();
    QCOMPARE(changed.count(), 2);
    QCOMPARE(changed.at(1).at(0).value<QModelIndex>().row(), 0);
    QCOMPARE(changed.at(1).at(1).value<QModelIndex>().row(), 1999);
    QCOMPARE(session.factsReads + session.settingsReads, reads);
}

void AppToolPrepareViewsTest::tableSortsStably()
{
    PrepareViewsTestSession session(nullptr);
    setFramePages(&session);
    pdf::PDFAppPrepareTableView* view = new pdf::PDFAppPrepareTableView(&session, nullptr);
    PDFAppPrepareTableModel* model = view->getModel();
    QSignalSpy status(view, &pdf::PDFAppPrepareTableView::statusTextChanged);
    const int sorts = model->getSortCount();

    // Detected skew ascending: "–" (page 9) first, then 0.00° ... 2.10° (frame r1.2 sorted by detected skew)
    model->sort(PDFAppPrepareTableModel::DetectedSkewColumn, Qt::AscendingOrder);
    QCOMPARE(model->getSortCount(), sorts + 1);
    QCOMPARE(getOrder(model), (std::vector<pdf::PDFInteger>{ 8, 7, 1, 5, 3, 4, 9, 0, 2, 6 }));
    QCOMPARE(model->data(model->index(0, PDFAppPrepareTableModel::PageColumn)).toString(), QStringLiteral("Page 9"));
    QCOMPARE(model->getRow(2), 8);

    // The status from the event loop: "Table view · sorted by detected skew"
    QCOMPARE(status.count(), 0);
    processEvents();
    QCOMPARE(status.count(), 1);
    QCOMPARE(view->getStatusText(), QStringLiteral("Table view · sorted by detected skew"));

    // Descending: the values reversed, "–" last
    model->sort(PDFAppPrepareTableModel::DetectedSkewColumn, Qt::DescendingOrder);
    QCOMPARE(getOrder(model), (std::vector<pdf::PDFInteger>{ 6, 2, 0, 9, 4, 3, 5, 1, 7, 8 }));

    // Equal values keep the order of the pages in both directions
    session.facts[1].detectedSkew = 0.10;
    model->sort(PDFAppPrepareTableModel::DetectedSkewColumn, Qt::AscendingOrder);
    QCOMPARE(getOrder(model), (std::vector<pdf::PDFInteger>{ 8, 7, 5, 1, 3, 4, 9, 0, 2, 6 }));
    model->sort(PDFAppPrepareTableModel::DetectedSkewColumn, Qt::DescendingOrder);
    QCOMPARE(getOrder(model), (std::vector<pdf::PDFInteger>{ 6, 2, 0, 9, 4, 1, 3, 5, 7, 8 }));

    // The applied skew: "–" first, then the angles; the split: none before side by side
    model->sort(PDFAppPrepareTableModel::AppliedSkewColumn, Qt::AscendingOrder);
    QCOMPARE(getOrder(model), (std::vector<pdf::PDFInteger>{ 1, 3, 5, 7, 8, 4, 9, 0, 2, 6 }));
    model->sort(PDFAppPrepareTableModel::SplitColumn, Qt::AscendingOrder);
    QCOMPARE(getOrder(model), (std::vector<pdf::PDFInteger>{ 0, 1, 2, 4, 6, 7, 8, 9, 3, 5 }));

    // The page descending, then back to the page
    model->sort(PDFAppPrepareTableModel::PageColumn, Qt::DescendingOrder);
    QCOMPARE(getOrder(model), (std::vector<pdf::PDFInteger>{ 9, 8, 7, 6, 5, 4, 3, 2, 1, 0 }));
    retireAndFlush(view);
}

void AppToolPrepareViewsTest::tableChangedRowKeepsPlaceUntilSort()
{
    PrepareViewsTestSession session(nullptr);
    setFramePages(&session);
    pdf::PDFAppPrepareTableView* view = new pdf::PDFAppPrepareTableView(&session, nullptr);
    PDFAppPrepareTableModel* model = view->getModel();
    model->sort(PDFAppPrepareTableModel::DetectedSkewColumn, Qt::AscendingOrder);
    const std::vector<pdf::PDFInteger> sortedOrder = getOrder(model);
    const int sorts = model->getSortCount();

    // Page 3 gets the smallest skew: its row is repainted where it is, nothing is sorted
    session.facts[2].detectedSkew = 0.01;
    Q_EMIT session.pageChanged(2);
    QCOMPARE(getOrder(model), sortedOrder);
    QCOMPARE(model->getSortCount(), sorts);
    QCOMPARE(model->data(model->index(model->getRow(2), PDFAppPrepareTableModel::DetectedSkewColumn)).toString(), QStringLiteral("0.01°"));

    // A new revision sorts again by the same column: one pass, page 3 after 0.00°
    session.newRevision();
    QCOMPARE(model->getSortCount(), sorts + 1);
    QCOMPARE(model->getRevision(), session.revision);
    QCOMPARE(getOrder(model), (std::vector<pdf::PDFInteger>{ 8, 7, 2, 1, 5, 3, 4, 9, 0, 6 }));
    retireAndFlush(view);
}

void AppToolPrepareViewsTest::tableEditsAppliedSkewByKeyboard()
{
    PrepareViewsTestSession session(nullptr);
    setFramePages(&session);
    pdf::PDFAppPrepareTableView* view = new pdf::PDFAppPrepareTableView(&session, nullptr);
    view->resize(800, 500);
    view->show();
    view->setCurrentPage(1);
    processEvents();

    // F2 on the row edits its applied skew (the current cell is the page)
    pdf::PDFAppPrepareTableTree* tree = view->getTree();
    tree->setFocus();
    QCOMPARE(tree->currentIndex().column(), int(PDFAppPrepareTableModel::PageColumn));
    QTest::keyClick(tree, Qt::Key_F2);
    QPointer<pdf::PDFDoubleSpinBox> editor = tree->findChild<pdf::PDFDoubleSpinBox*>(QStringLiteral("prepareTableSkewEditor"));
    QVERIFY(editor);
    QCOMPARE(editor->accessibleName(), QStringLiteral("Applied skew of page 2"));

    // 1.5° and Enter: written through the session, the switch on; the cell shows the new value
    editor->setValue(1.5);
    QTest::keyClick(editor.data(), Qt::Key_Return);
    processEvents();    // the delegate commits and closes from the event loop
    QVERIFY(!editor || !editor->isVisible());
    QCOMPARE(session.writes, 1);
    QVERIFY(session.settings[1].isDeskewOn);
    QCOMPARE(session.settings[1].deskewAngle, 1.5);
    QCOMPARE(view->getModel()->data(view->getModel()->index(1, PDFAppPrepareTableModel::AppliedSkewColumn)).toString(), QStringLiteral("1.50°"));
    QVERIFY(view->getRefusalText().isEmpty());
    retireAndFlush(view);
}

void AppToolPrepareViewsTest::tableRefusesValueWithReason()
{
    PrepareViewsTestSession session(nullptr);
    setFramePages(&session);
    pdf::PDFAppPrepareTableView* view = new pdf::PDFAppPrepareTableView(&session, nullptr);
    PDFAppPrepareTableModel* model = view->getModel();
    const QModelIndex applied = model->index(4, PDFAppPrepareTableModel::AppliedSkewColumn);
    const pdf::PDFScanPreparationPageSettings before = session.settings[4];

    // 12° is beyond the bound of the session: not written, the reason of the session under the table
    QVERIFY(!model->setData(applied, 12.0));
    QCOMPARE(session.writes, 0);
    QVERIFY(session.settings[4] == before);
    QCOMPARE(view->getRefusalText(), PrepareViewsTestSession::getAngleRefusal());

    // Not a number: refused too, written nothing
    QVERIFY(!model->setData(applied, std::numeric_limits<double>::quiet_NaN()));
    QCOMPARE(session.writes, 0);
    QCOMPARE(view->getRefusalText(), PrepareViewsTestSession::getAngleRefusal());

    // Another column or role writes nothing
    QVERIFY(!model->setData(model->index(4, PDFAppPrepareTableModel::DetectedSkewColumn), 1.0));
    QVERIFY(!model->setData(applied, 1.0, Qt::DisplayRole));
    QCOMPARE(session.checks, 2);

    // A value within the bound is written and the reason goes
    QVERIFY(model->setData(applied, -0.5));
    QCOMPARE(session.writes, 1);
    QCOMPARE(session.settings[4].deskewAngle, -0.5);
    QVERIFY(view->getRefusalText().isEmpty());
    retireAndFlush(view);
}

void AppToolPrepareViewsTest::tableRevisionDuringEditWritesNothing()
{
    PrepareViewsTestSession session(nullptr);
    setFramePages(&session);
    pdf::PDFAppPrepareTableView* view = new pdf::PDFAppPrepareTableView(&session, nullptr);
    view->resize(800, 500);
    view->show();
    view->setCurrentPage(3);
    processEvents();
    pdf::PDFAppPrepareTableTree* tree = view->getTree();
    tree->setFocus();
    QTest::keyClick(tree, Qt::Key_F2);
    QPointer<pdf::PDFDoubleSpinBox> editor = tree->findChild<pdf::PDFDoubleSpinBox*>(QStringLiteral("prepareTableSkewEditor"));
    QVERIFY(editor);
    editor->setValue(2.5);

    // A new revision with the cell edited: the editor closes without its commit
    session.newRevision();
    if (editor)
    {
        QTest::keyClick(editor.data(), Qt::Key_Return);
    }
    processEvents();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(!editor);
    QCOMPARE(session.writes, 0);
    QCOMPARE(session.checks, 0);

    // A value of the rows of an older revision (the session moved on without a signal yet) is not written
    ++session.revision;
    QVERIFY(!view->getModel()->setData(view->getModel()->index(3, PDFAppPrepareTableModel::AppliedSkewColumn), 1.0));
    QCOMPARE(session.writes, 0);
    QCOMPARE(session.checks, 0);
    retireAndFlush(view);
}

void AppToolPrepareViewsTest::tableCurrentPageFromEventLoop()
{
    PrepareViewsTestSession session(nullptr);
    setFramePages(&session);
    pdf::PDFAppPrepareTableView* view = new pdf::PDFAppPrepareTableView(&session, nullptr);
    view->resize(800, 500);
    view->show();
    QSignalSpy current(view, &pdf::PDFAppPrepareTableView::currentPageChanged);

    // The setter selects the row and emits nothing (also not from the event loop)
    view->setCurrentPage(4);
    processEvents();
    QCOMPARE(view->getCurrentPage(), pdf::PDFInteger(4));
    QCOMPARE(view->getTree()->currentIndex().row(), view->getModel()->getRow(4));
    QCOMPARE(current.count(), 0);

    // Down by the keyboard: the next row of the order of the table, told from the event loop
    view->getModel()->sort(PDFAppPrepareTableModel::DetectedSkewColumn, Qt::AscendingOrder);
    view->getTree()->setFocus();
    QTest::keyClick(view->getTree(), Qt::Key_Down);
    QCOMPARE(current.count(), 0);
    processEvents();
    QCOMPARE(current.count(), 1);
    QCOMPARE(current.at(0).at(0).toLongLong(), qint64(9));   // after 0.42° (page 5) comes 0.94° (page 10)
    QCOMPARE(view->getCurrentPage(), pdf::PDFInteger(9));

    // A new revision keeps the current page that it still has
    session.newRevision();
    processEvents();
    QCOMPARE(view->getTree()->currentIndex().row(), view->getModel()->getRow(9));
    QCOMPARE(current.count(), 1);
    retireAndFlush(view);
}

void AppToolPrepareViewsTest::tableSortsByKeyboard()
{
    PrepareViewsTestSession session(nullptr);
    setFramePages(&session);
    pdf::PDFAppPrepareTableView* view = new pdf::PDFAppPrepareTableView(&session, nullptr);
    view->resize(800, 500);
    view->show();
    pdf::PDFAppPrepareTableTree* tree = view->getTree();
    tree->setFocus();

    // Ctrl+Right: the next column (Class); Ctrl+Down: descending; Ctrl+Left: back to the page
    QTest::keyClick(tree, Qt::Key_Right, Qt::ControlModifier);
    QCOMPARE(view->getModel()->getSortColumn(), int(PDFAppPrepareTableModel::ClassColumn));
    QCOMPARE(view->getModel()->getSortOrder(), Qt::AscendingOrder);
    QCOMPARE(getOrder(view->getModel()), (std::vector<pdf::PDFInteger>{ 8, 0, 1, 2, 3, 4, 5, 7, 9, 6 }));
    QTest::keyClick(tree, Qt::Key_Down, Qt::ControlModifier);
    QCOMPARE(view->getModel()->getSortOrder(), Qt::DescendingOrder);
    QCOMPARE(getOrder(view->getModel()), (std::vector<pdf::PDFInteger>{ 6, 0, 1, 2, 3, 4, 5, 7, 9, 8 }));
    QTest::keyClick(tree, Qt::Key_Left, Qt::ControlModifier);
    QCOMPARE(view->getModel()->getSortColumn(), int(PDFAppPrepareTableModel::PageColumn));
    processEvents();
    QCOMPARE(view->getStatusText(), QStringLiteral("Table view · sorted by page"));
    retireAndFlush(view);
}

// ------------------------------------------------------------------------------------------------ the result view

void AppToolPrepareViewsTest::resultShowsTheOutputPages()
{
    // Page 4 of r1.3: split side by side, straightened and cropped; its output pages are 5 and 6
    PrepareViewsTestSession session(nullptr);
    session.setPages(10);
    pdf::PDFScanPreparationPageFacts& facts = session.facts[3];
    facts.isChanged = true;
    facts.isSplit = true;
    facts.isStraightened = true;
    facts.isCropped = true;
    facts.outputPageCount = 2;
    facts.firstOutputPage = 4;
    session.settings[3].splitMode = pdf::PDFScanPreparationPageSettings::SplitMode::SideBySide;

    pdf::PDFAppPrepareResultView* view = new pdf::PDFAppPrepareResultView(&session, nullptr);
    view->resize(800, 600);
    view->show();
    processEvents();
    QSignalSpy status(view, &pdf::PDFAppPrepareResultView::statusTextChanged);

    // The request comes from the event loop, one per change of the page
    view->setCurrentPage(3);
    QCOMPARE(status.count(), 1);
    QCOMPARE(view->getStatusText(), QStringLiteral("Result view · output pages of page 4"));
    QCOMPARE(session.previewRequests.size(), size_t(0));
    QCOMPARE(view->getState(), pdf::PDFAppPrepareResultView::State::Waiting);
    QCOMPARE(view->getMessageText(), QStringLiteral("Rendering the output pages…"));
    processEvents();
    QCOMPARE(session.previewRequests.size(), size_t(1));
    QCOMPARE(session.previewRequests.back().pageIndex, pdf::PDFInteger(3));

    // Two pictures side by side: each at most half of the width of the view in device pixels
    const QSize requested = session.previewRequests.back().size;
    const double ratio = view->devicePixelRatioF();
    QVERIFY(requested.width() > 0 && requested.height() > 0);
    QVERIFY(requested.width() <= int(std::ceil((800 - 2 * pdf::PDFAppPrepareResultView::MARGIN - pdf::PDFAppPrepareResultView::PICTURE_GAP) / 2.0 * ratio)));
    QVERIFY(requested.height() <= int(std::ceil((600 - 2 * pdf::PDFAppPrepareResultView::MARGIN) * ratio)));

    // The answer: the two output pages with their captions and the sentence of r1.3
    Q_EMIT session.previewFinished(session.createPreview(2));
    QCOMPARE(view->getState(), pdf::PDFAppPrepareResultView::State::Shown);
    QCOMPARE(view->getShownPictureCount(), 2);
    QVERIFY(view->getPicture(0)->isVisible() && view->getPicture(1)->isVisible());
    QCOMPARE(view->getPicture(0)->accessibleName(), QStringLiteral("Output page 5"));
    QCOMPARE(view->getPicture(1)->accessibleName(), QStringLiteral("Output page 6"));
    QCOMPARE(view->getSentenceText(), QStringLiteral("Rendered from the really prepared document: page 4 split side by side, straightened and cropped."));
    QVERIFY(view->getMessageText().isEmpty());

    // A split of an earlier page moves the numbers (the facts of the session), without a new render
    session.facts[3].firstOutputPage = 5;
    Q_EMIT session.pageChanged(1);
    processEvents();
    QCOMPARE(view->getPicture(0)->accessibleName(), QStringLiteral("Output page 6"));
    QCOMPARE(session.previewRequests.size(), size_t(1));

    // The sentences of the other pages
    pdf::PDFScanPreparationPageFacts plain;
    QCOMPARE(pdf::PDFAppPrepareResultView::getSentence(0, plain, pdf::PDFScanPreparationPageSettings()), QStringLiteral("Rendered from the really prepared document: page 1 is not changed."));
    plain.isCropped = true;
    QCOMPARE(pdf::PDFAppPrepareResultView::getSentence(0, plain, pdf::PDFScanPreparationPageSettings()), QStringLiteral("Rendered from the really prepared document: page 1 cropped."));
    plain.isStraightened = true;
    QCOMPARE(pdf::PDFAppPrepareResultView::getSentence(0, plain, pdf::PDFScanPreparationPageSettings()), QStringLiteral("Rendered from the really prepared document: page 1 straightened and cropped."));
    retireAndFlush(view);
}

void AppToolPrepareViewsTest::resultDropsLateAnswers()
{
    PrepareViewsTestSession session(nullptr);
    session.setPages(10);
    pdf::PDFAppPrepareResultView* view = new pdf::PDFAppPrepareResultView(&session, nullptr);
    view->resize(800, 600);
    view->show();
    view->setCurrentPage(3);
    processEvents();
    QCOMPARE(session.previewRequests.size(), size_t(1));
    const pdf::PDFScanPreparationPreview oldPage = session.createPreview(1);

    // Another page: the awaited render is canceled and a new one asked
    view->setCurrentPage(4);
    QCOMPARE(*session.cancelPreviews, 1);
    processEvents();
    QCOMPARE(session.previewRequests.size(), size_t(2));

    // The late answer of page 4 and an answer of older settings are dropped
    Q_EMIT session.previewFinished(oldPage);
    QCOMPARE(view->getState(), pdf::PDFAppPrepareResultView::State::Waiting);
    pdf::PDFScanPreparationPreview older = session.createPreview(1);
    older.generation = session.generation - 1;
    Q_EMIT session.previewFinished(older);
    QCOMPARE(view->getState(), pdf::PDFAppPrepareResultView::State::Waiting);
    pdf::PDFScanPreparationPreview otherRevision = session.createPreview(1);
    otherRevision.revision = session.revision + 1;
    Q_EMIT session.previewFinished(otherRevision);
    QCOMPARE(view->getState(), pdf::PDFAppPrepareResultView::State::Waiting);

    // The awaited one is shown - once (a second copy of it is not awaited any more)
    Q_EMIT session.previewFinished(session.createPreview(1));
    QCOMPARE(view->getState(), pdf::PDFAppPrepareResultView::State::Shown);
    QCOMPARE(view->getShownPictureCount(), 1);
    QVERIFY(!view->getPicture(1)->isVisible());
    QCOMPARE(view->getPicture(0)->accessibleName(), QStringLiteral("Output page 5"));

    // A new revision drops the pictures of the old one and asks again
    session.newRevision();
    QCOMPARE(view->getState(), pdf::PDFAppPrepareResultView::State::Waiting);
    QCOMPARE(view->getShownPictureCount(), 0);
    processEvents();
    QCOMPARE(session.previewRequests.size(), size_t(3));
    retireAndFlush(view);
}

void AppToolPrepareViewsTest::resultShowsTheReasonOfARefusal()
{
    PrepareViewsTestSession session(nullptr);
    session.setPages(3);
    session.previewOutcome = pdf::PDFOCRPartOutcome::refused(QStringLiteral("The page cannot be rendered now."));
    pdf::PDFAppPrepareResultView* view = new pdf::PDFAppPrepareResultView(&session, nullptr);
    view->resize(600, 400);
    view->show();
    view->setCurrentPage(1);
    processEvents();

    // The refusal of the request
    QCOMPARE(view->getState(), pdf::PDFAppPrepareResultView::State::Refused);
    QCOMPARE(view->getMessageText(), QStringLiteral("The page cannot be rendered now."));

    // A failed render: its reason
    session.previewOutcome = pdf::PDFOCRPartOutcome::done();
    Q_EMIT session.pageChanged(1);
    processEvents();
    QCOMPARE(view->getState(), pdf::PDFAppPrepareResultView::State::Waiting);
    pdf::PDFScanPreparationPreview failed = session.createPreview(0);
    failed.outcome = pdf::PDFOCRPartOutcome::failed(QStringLiteral("The content stream is damaged."));
    Q_EMIT session.previewFinished(failed);
    QCOMPARE(view->getState(), pdf::PDFAppPrepareResultView::State::Refused);
    QCOMPARE(view->getMessageText(), QStringLiteral("The content stream is damaged."));

    // A page the session does not have: nothing is asked
    const size_t requests = session.previewRequests.size();
    view->setCurrentPage(7);
    processEvents();
    QCOMPARE(session.previewRequests.size(), requests);
    QCOMPARE(view->getState(), pdf::PDFAppPrepareResultView::State::Empty);
    retireAndFlush(view);
}

void AppToolPrepareViewsTest::resultAsksAgainFromEventLoop()
{
    PrepareViewsTestSession session(nullptr);
    session.setPages(10);
    pdf::PDFAppPrepareResultView* view = new pdf::PDFAppPrepareResultView(&session, nullptr);
    view->resize(800, 600);
    view->show();
    view->setCurrentPage(3);
    processEvents();
    Q_EMIT session.previewFinished(session.createPreview(1));
    QCOMPARE(view->getState(), pdf::PDFAppPrepareResultView::State::Shown);
    const size_t requests = session.previewRequests.size();

    // A change of the settings of the page: nothing inside the emission, one request from the event loop for two
    // emissions; the pictures stay until the answer
    Q_EMIT session.pageChanged(3);
    Q_EMIT session.pageChanged(3);
    QCOMPARE(session.previewRequests.size(), requests);
    processEvents();
    QCOMPARE(session.previewRequests.size(), requests + 1);
    QCOMPARE(view->getShownPictureCount(), 1);

    // Another page: no render
    Q_EMIT session.pageChanged(7);
    processEvents();
    QCOMPARE(session.previewRequests.size(), requests + 1);

    // More pages at once, a resize: each one request
    Q_EMIT session.pagesChanged();
    processEvents();
    QCOMPARE(session.previewRequests.size(), requests + 2);
    view->resize(400, 300);
    processEvents();
    QCOMPARE(session.previewRequests.size(), requests + 3);
    view->resize(400, 300);
    processEvents();
    QCOMPARE(session.previewRequests.size(), requests + 3);
    retireAndFlush(view);
}

void AppToolPrepareViewsTest::resultRequestSizeIsBounded()
{
    using View = pdf::PDFAppPrepareResultView;
    const qint64 maximum = pdf::PDFScanPreparationSession::MAXIMUM_PREVIEW_PIXELS;

    // Two pictures of a place 800 x 600 at the ratio 2: (800 - 16) / 2 x 2 = 784 by 1 200
    QCOMPARE(View::getRequestSize(QSize(800, 600), 2.0, 2), QSize(784, 1200));
    QCOMPARE(View::getRequestSize(QSize(800, 600), 1.0, 1), QSize(800, 600));

    // A huge place or ratio stays within the pixels of the session
    for (const qreal ratio : { 1.0, 4.0, 1000.0 })
    {
        const QSize size = View::getRequestSize(QSize(100000, 80000), ratio, 1);
        QVERIFY(size.width() > 0 && size.height() > 0);
        QVERIFY(qint64(size.width()) * qint64(size.height()) <= maximum);
    }

    // A ratio that is no number, an empty or negative place: at least one pixel
    QCOMPARE(View::getRequestSize(QSize(300, 200), std::numeric_limits<qreal>::quiet_NaN(), 1), QSize(300, 200));
    QCOMPARE(View::getRequestSize(QSize(300, 200), -2.0, 1), QSize(300, 200));
    QCOMPARE(View::getRequestSize(QSize(-5, -5), 1.0, 2), QSize(1, 1));
}

void AppToolPrepareViewsTest::resultHiddenOrRetiredCancels()
{
    PrepareViewsTestSession session(nullptr);
    session.setPages(5);
    pdf::PDFAppPrepareResultView* view = new pdf::PDFAppPrepareResultView(&session, nullptr);
    view->resize(600, 400);
    view->show();
    view->setCurrentPage(2);
    processEvents();
    QCOMPARE(session.previewRequests.size(), size_t(1));

    // Hidden while the render is awaited: canceled; shown again: asked again
    view->hide();
    QCOMPARE(*session.cancelPreviews, 1);
    processEvents();
    QCOMPARE(session.previewRequests.size(), size_t(1));
    view->show();
    processEvents();
    QCOMPARE(session.previewRequests.size(), size_t(2));

    // Retired while the render is awaited: canceled by the hook; the late answer reaches nothing
    QPointer<pdf::PDFAppPrepareResultView> guard(view);
    pdf::PDFDeferredDeletion::retire(view);
    QCOMPARE(*session.cancelPreviews, 2);
    Q_EMIT session.previewFinished(session.createPreview(1));
    pdf::PDFDeferredDeletion::flush();
    QVERIFY(!guard);
}

// --------------------------------------------------------------------------------------------- the question r1.7

void AppToolPrepareViewsTest::layerWithoutPagesAnswersSkipLater()
{
    PrepareViewsTestSession session(nullptr);
    session.setPages(4);
    QWidget* host = new QWidget();
    QPointer<pdf::PDFAppPrepareLayerQuestion> question = pdf::PDFAppPrepareLayerQuestion::ask(&session, pdf::PDFOCRDocumentFacts(), host);
    QVERIFY(question);
    QSignalSpy answered(question.data(), &pdf::PDFAppPrepareLayerQuestion::answered);

    // No dialog; Skip from the event loop, never inside ask
    QVERIFY(!question->getDialog());
    QVERIFY(!host->findChild<pdf::PDFAppDocumentChoiceDialog*>());
    QCOMPARE(answered.count(), 0);
    processEvents();
    QCOMPARE(answered.count(), 1);
    QCOMPARE(answered.at(0).at(0).value<pdf::PDFAppPrepareLayerQuestion::Answer>(), pdf::PDFAppPrepareLayerQuestion::Answer::Skip);
    QVERIFY(pdf::PDFAppPrepareLayerQuestion::toLayerAction(pdf::PDFAppPrepareLayerQuestion::Answer::Skip) == std::optional(pdf::PDFScanPreparation::LayerAction::Skip));

    // Without a session: Cancel, also later
    QPointer<pdf::PDFAppPrepareLayerQuestion> noSession = pdf::PDFAppPrepareLayerQuestion::ask(nullptr, pdf::PDFOCRDocumentFacts(), host);
    QSignalSpy canceled(noSession.data(), &pdf::PDFAppPrepareLayerQuestion::answered);
    QCOMPARE(canceled.count(), 0);
    processEvents();
    QCOMPARE(canceled.count(), 1);
    QCOMPARE(canceled.at(0).at(0).value<pdf::PDFAppPrepareLayerQuestion::Answer>(), pdf::PDFAppPrepareLayerQuestion::Answer::Cancel);
    QVERIFY(!pdf::PDFAppPrepareLayerQuestion::toLayerAction(pdf::PDFAppPrepareLayerQuestion::Answer::Cancel).has_value());

    // An answered question goes by itself
    pdf::PDFDeferredDeletion::flush();
    QVERIFY(!question && !noSession);
    retireAndFlush(host);
}

void AppToolPrepareViewsTest::layerTextsAndButtonsOfTheFrame()
{
    // Pages 3, 7 and 12 have the layer; a changed page 1 has annotations that are not rotated; the document is signed
    PrepareViewsTestSession session(nullptr);
    session.setPages(14);
    session.layerPages = { 2, 6, 11 };
    session.forecast.outcome = pdf::PDFOCRPartOutcome::done();
    session.forecast.pagesWithWarnings = 1;
    session.facts[0].isChanged = true;
    session.facts[0].warnings = quint32(pdf::PDFScanPreparationWarning::AnnotationsNotRotated);
    pdf::PDFOCRDocumentFacts documentFacts;
    documentFacts.hasSignatures = true;

    QWidget* host = new QWidget();
    host->resize(900, 700);
    host->show();
    QPointer<pdf::PDFAppPrepareLayerQuestion> question = pdf::PDFAppPrepareLayerQuestion::ask(&session, documentFacts, host);
    QPointer<pdf::PDFAppDocumentChoiceDialog> dialog = question->getDialog();
    QVERIFY(dialog);
    QCOMPARE(dialog->objectName(), QStringLiteral("prepareLayerQuestion"));

    // The texts of r1.7 (the list of the pages is the page list of the application)
    const QString title = QStringLiteral("3 changed pages have a text layer from PDF4QT");
    const QString text = QStringLiteral("Pages 3, 7, 12. The layer would not fit the changed page (text outside of the visible area, a duplicated layer of the split "
                                        "pages). Skip these pages, or remove their text layer from PDF4QT and recognize them again after the preparation. "
                                        "Corrections saved in an OCR project are not loaded for the changed pages. Annotations of the straightened pages are not "
                                        "rotated. The document is signed; the change invalidates the signatures.");
    QCOMPARE(pdf::PDFAppPrepareLayerQuestion::getTitle(3), title);
    QVERIFY(hasLabel(dialog, title));
    QVERIFY(hasLabel(dialog, text));

    // The buttons: Cancel, "Remove the Text Layer and Continue", "Skip These Pages" (Primary = the default button)
    QPushButton* cancel = dialog->findChild<QPushButton*>(QStringLiteral("prepareLayerCancel"));
    QPushButton* remove = dialog->findChild<QPushButton*>(QStringLiteral("prepareLayerRemove"));
    QPushButton* skip = dialog->findChild<QPushButton*>(QStringLiteral("prepareLayerSkip"));
    QVERIFY(cancel && remove && skip);
    QCOMPARE(cancel->text(), QStringLiteral("Cancel"));
    QCOMPARE(remove->text(), QStringLiteral("Remove the Text Layer and Continue"));
    QCOMPARE(skip->text(), QStringLiteral("Skip These Pages"));
    QVERIFY(skip->isDefault());
    QVERIFY(!remove->isDefault() && !cancel->isDefault());

    // One page, both notes, not signed
    pdf::PDFAppPrepareNotes notes;
    notes.hasAnnotationsNotRotated = true;
    notes.hasTextOutsideCrop = true;
    QCOMPARE(pdf::PDFAppPrepareLayerQuestion::getTitle(1), QStringLiteral("1 changed page has a text layer from PDF4QT"));
    QVERIFY(pdf::PDFAppPrepareLayerQuestion::getText({ 4 }, notes, false).startsWith(QStringLiteral("Page 5. The layer")));
    QVERIFY(pdf::PDFAppPrepareLayerQuestion::getText({ 4 }, notes, false).endsWith(QStringLiteral(
        "Annotations of the straightened pages are not rotated; text outside the cropped area stays in the file.")));

    skip->click();
    processEvents();
    pdf::PDFDeferredDeletion::flush();
    QVERIFY(!question && !dialog);
    retireAndFlush(host);
}

void AppToolPrepareViewsTest::layerAnswers_data()
{
    QTest::addColumn<QString>("button");
    QTest::addColumn<int>("answer");
    QTest::newRow("skip") << QStringLiteral("prepareLayerSkip") << int(pdf::PDFAppPrepareLayerQuestion::Answer::Skip);
    QTest::newRow("remove") << QStringLiteral("prepareLayerRemove") << int(pdf::PDFAppPrepareLayerQuestion::Answer::RemoveLayer);
    QTest::newRow("cancel") << QStringLiteral("prepareLayerCancel") << int(pdf::PDFAppPrepareLayerQuestion::Answer::Cancel);
    QTest::newRow("escape") << QString() << int(pdf::PDFAppPrepareLayerQuestion::Answer::Cancel);
}

void AppToolPrepareViewsTest::layerAnswers()
{
    QFETCH(QString, button);
    QFETCH(int, answer);

    PrepareViewsTestSession session(nullptr);
    session.setPages(3);
    session.layerPages = { 1 };
    QWidget* host = new QWidget();
    host->show();
    QPointer<pdf::PDFAppPrepareLayerQuestion> question = pdf::PDFAppPrepareLayerQuestion::ask(&session, pdf::PDFOCRDocumentFacts(), host);
    QSignalSpy answered(question.data(), &pdf::PDFAppPrepareLayerQuestion::answered);
    QPointer<pdf::PDFAppDocumentChoiceDialog> dialog = question->getDialog();
    QVERIFY(dialog);

    // The answer of the button, exactly once
    if (button.isEmpty())
    {
        QTest::keyClick(dialog.data(), Qt::Key_Escape);
    }
    else
    {
        QPushButton* pushButton = dialog->findChild<QPushButton*>(button);
        QVERIFY(pushButton);
        pushButton->click();
    }
    processEvents();
    QCOMPARE(answered.count(), 1);
    QCOMPARE(int(answered.at(0).at(0).value<pdf::PDFAppPrepareLayerQuestion::Answer>()), answer);

    // The layer action of the plan
    const std::optional<pdf::PDFScanPreparation::LayerAction> action = pdf::PDFAppPrepareLayerQuestion::toLayerAction(pdf::PDFAppPrepareLayerQuestion::Answer(answer));
    switch (pdf::PDFAppPrepareLayerQuestion::Answer(answer))
    {
        case pdf::PDFAppPrepareLayerQuestion::Answer::Skip:
            QVERIFY(action == std::optional(pdf::PDFScanPreparation::LayerAction::Skip));
            break;
        case pdf::PDFAppPrepareLayerQuestion::Answer::RemoveLayer:
            QVERIFY(action == std::optional(pdf::PDFScanPreparation::LayerAction::RemoveLayer));
            break;
        case pdf::PDFAppPrepareLayerQuestion::Answer::Cancel:
            QVERIFY(!action.has_value());
            break;
    }

    // A new revision after the answer changes nothing
    session.newRevision();
    processEvents();
    QCOMPARE(answered.count(), 1);
    pdf::PDFDeferredDeletion::flush();
    QVERIFY(!question && !dialog);
    retireAndFlush(host);
}

void AppToolPrepareViewsTest::layerRevisionClosesWithCancel()
{
    PrepareViewsTestSession session(nullptr);
    session.setPages(3);
    session.layerPages = { 0, 2 };
    QWidget* host = new QWidget();
    host->show();
    QPointer<pdf::PDFAppPrepareLayerQuestion> question = pdf::PDFAppPrepareLayerQuestion::ask(&session, pdf::PDFOCRDocumentFacts(), host);
    QSignalSpy answered(question.data(), &pdf::PDFAppPrepareLayerQuestion::answered);
    QPointer<pdf::PDFAppDocumentChoiceDialog> dialog = question->getDialog();
    QVERIFY(dialog && dialog->isVisible());

    // A new revision with the question open: the dialog closes, the answer is Cancel (from the event loop)
    session.newRevision();
    QVERIFY(!question->getDialog());
    QCOMPARE(answered.count(), 0);
    processEvents();
    QCOMPARE(answered.count(), 1);
    QCOMPARE(answered.at(0).at(0).value<pdf::PDFAppPrepareLayerQuestion::Answer>(), pdf::PDFAppPrepareLayerQuestion::Answer::Cancel);
    pdf::PDFDeferredDeletion::flush();
    QVERIFY(!dialog && !question);
    retireAndFlush(host);
}

void AppToolPrepareViewsTest::layerPageListIsBounded()
{
    // 500 changed pages with a layer, none next to another: the list has PAGE_LIST_PARTS numbers and "…"
    std::vector<pdf::PDFInteger> pages;
    for (pdf::PDFInteger i = 0; i < 500; ++i)
    {
        pages.push_back(2 * i);
    }
    const QString text = pdf::PDFAppPrepareLayerQuestion::getText(pages, pdf::PDFAppPrepareNotes(), false);
    QVERIFY(text.startsWith(QStringLiteral("Pages 1, 3, 5, 7, 9, 11, …. The layer")));
    QCOMPARE(pdf::PDFAppPrepareLayerQuestion::getTitle(500), QStringLiteral("500 changed pages have a text layer from PDF4QT"));

    // A run of pages is a range
    QVERIFY(pdf::PDFAppPrepareLayerQuestion::getText({ 0, 1, 2, 7 }, pdf::PDFAppPrepareNotes(), false).startsWith(QStringLiteral("Pages 1–3, 8. ")));
}

// ---------------------------------------------------------------------------------------------- the facts r1.8

void AppToolPrepareViewsTest::factsOfTheFrame()
{
    // r1.8: 24 pages prepared of 48, 52 pages after 4 splits; 12 straightened, 40 cropped; 3 layers removed
    PrepareViewsTestSession session(nullptr);
    session.setPages(48);
    session.forecast.outcome = pdf::PDFOCRPartOutcome::done();
    session.forecast.sourcePages = 48;
    session.forecast.outputPages = 52;
    session.forecast.changedPages = 24;
    session.forecast.straightenedPages = 12;
    session.forecast.splitPages = 4;
    session.forecast.croppedPages = 40;
    session.forecast.pagesWithWarnings = 2;
    session.layerPages = { 2, 6, 11 };
    session.facts[3].isChanged = true;
    session.facts[3].warnings = quint32(pdf::PDFScanPreparationWarning::AnnotationsNotRotated);
    session.facts[9].isChanged = true;
    session.facts[9].warnings = quint32(pdf::PDFScanPreparationWarning::TextOutsideCrop);

    const pdf::PDFAppPrepareFacts facts = pdf::PDFAppPrepareFacts::create(&session, pdf::PDFScanPreparation::LayerAction::RemoveLayer);
    QVERIFY(facts.isValid());
    QCOMPARE(facts.getTitle(), QStringLiteral("24 pages prepared – the document has 52 pages"));
    QCOMPARE(facts.getSubtitle(), QStringLiteral("Nothing has been written yet – choose what to do with the result. Annotations of the straightened pages were not "
                                                 "rotated; text outside the cropped area stays in the file."));

    const std::vector<pdf::PDFDocumentToolFact> rows = facts.getFacts();
    QCOMPARE(rows.size(), size_t(5));
    const QStringList titles = { QStringLiteral("Straightened"), QStringLiteral("Split"), QStringLiteral("Cropped"), QStringLiteral("Text layer from PDF4QT removed"),
                                 QStringLiteral("Content") };
    const QStringList values = { QStringLiteral("12 pages"), QStringLiteral("4 spreads → 8 pages"), QStringLiteral("40 pages"),
                                 QStringLiteral("3 pages – recognize them again"), QStringLiteral("Not re-encoded · page labels renumbered") };
    for (size_t i = 0; i < rows.size(); ++i)
    {
        QCOMPARE(rows[i].title, titles[qsizetype(i)]);
        QCOMPARE(rows[i].value, values[qsizetype(i)]);
        QVERIFY(!rows[i].id.isEmpty());
    }

    // No split: the page labels are not renumbered; a count 0 has no row
    session.forecast.splitPages = 0;
    session.forecast.outputPages = 48;
    session.layerPages.clear();
    const std::vector<pdf::PDFDocumentToolFact> plain = pdf::PDFAppPrepareFacts::create(&session, pdf::PDFScanPreparation::LayerAction::RemoveLayer).getFacts();
    QCOMPARE(plain.size(), size_t(3));
    QCOMPARE(plain.back().value, QStringLiteral("Not re-encoded"));

    // A forecast that is no answer gives nothing
    session.forecast.outcome = pdf::PDFOCRPartOutcome::notBuilt("O8");
    QVERIFY(!pdf::PDFAppPrepareFacts::create(&session, pdf::PDFScanPreparation::LayerAction::Skip).isValid());
    QVERIFY(!pdf::PDFAppPrepareFacts::create(nullptr, pdf::PDFScanPreparation::LayerAction::Skip).isValid());
}

void AppToolPrepareViewsTest::factsSkipTakesSkippedPagesOut()
{
    PrepareViewsTestSession session(nullptr);
    session.setPages(48);
    session.forecast.outcome = pdf::PDFOCRPartOutcome::done();
    session.forecast.outputPages = 52;
    session.forecast.changedPages = 24;
    session.forecast.straightenedPages = 12;
    session.forecast.splitPages = 4;
    session.forecast.croppedPages = 40;
    session.forecast.pagesWithWarnings = 1;

    // The three pages with the layer: straightened and cropped; split (two output pages) and cropped; straightened -
    // and the only page whose annotations are not rotated
    session.layerPages = { 2, 6, 11 };
    session.facts[2].isChanged = true;
    session.facts[2].isStraightened = true;
    session.facts[2].isCropped = true;
    session.facts[2].warnings = quint32(pdf::PDFScanPreparationWarning::AnnotationsNotRotated);
    session.facts[6].isChanged = true;
    session.facts[6].isSplit = true;
    session.facts[6].outputPageCount = 2;
    session.facts[6].isCropped = true;
    session.facts[11].isChanged = true;
    session.facts[11].isStraightened = true;

    // Skip: the three pages stay as they are - they are not in the counts, their note neither
    const pdf::PDFAppPrepareFacts facts = pdf::PDFAppPrepareFacts::create(&session, pdf::PDFScanPreparation::LayerAction::Skip);
    QVERIFY(facts.isValid());
    QCOMPARE(facts.getPreparedPages(), 21);
    QCOMPARE(facts.getOutputPages(), 51);
    QCOMPARE(facts.getStraightenedPages(), 10);
    QCOMPARE(facts.getSplitPages(), 3);
    QCOMPARE(facts.getCroppedPages(), 38);
    QCOMPARE(facts.getRemovedLayerPages(), 0);
    QVERIFY(!facts.getNotes().hasAnnotationsNotRotated);
    QCOMPARE(facts.getTitle(), QStringLiteral("21 pages prepared – the document has 51 pages"));
    QCOMPARE(facts.getSubtitle(), QStringLiteral("Nothing has been written yet – choose what to do with the result."));
    for (const pdf::PDFDocumentToolFact& row : facts.getFacts())
    {
        QVERIFY(row.id != QLatin1String(pdf::PDFAppPrepareFacts::FACT_LAYER_REMOVED));
    }

    // RemoveLayer: the pages are prepared, their note is there
    const pdf::PDFAppPrepareFacts removed = pdf::PDFAppPrepareFacts::create(&session, pdf::PDFScanPreparation::LayerAction::RemoveLayer);
    QCOMPARE(removed.getPreparedPages(), 24);
    QCOMPARE(removed.getRemovedLayerPages(), 3);
    QVERIFY(removed.getNotes().hasAnnotationsNotRotated);

    // A count never falls below zero (a forecast smaller than the facts of the skipped pages)
    session.forecast.straightenedPages = 1;
    QCOMPARE(pdf::PDFAppPrepareFacts::create(&session, pdf::PDFScanPreparation::LayerAction::Skip).getStraightenedPages(), 0);
}

void AppToolPrepareViewsTest::factsFillTheResultDialog()
{
    PrepareViewsTestSession session(nullptr);
    session.setPages(4);
    session.forecast.outcome = pdf::PDFOCRPartOutcome::done();
    session.forecast.outputPages = 4;
    session.forecast.changedPages = 1;
    session.forecast.croppedPages = 1;
    const pdf::PDFAppPrepareFacts facts = pdf::PDFAppPrepareFacts::create(&session, pdf::PDFScanPreparation::LayerAction::Skip);

    // The title, the subtitle and exactly the rows of the frame
    pdf::PDFAppToolResultInput input;
    input.result.facts.push_back({ QStringLiteral("old"), QStringLiteral("Old"), QStringLiteral("1") });
    facts.fill(&input);
    QCOMPARE(input.title, QStringLiteral("1 page prepared – the document has 4 pages"));
    QCOMPARE(input.subtitle, QStringLiteral("Nothing has been written yet – choose what to do with the result."));
    QCOMPARE(input.result.facts.size(), size_t(2));
    QCOMPARE(input.result.facts[0].value, QStringLiteral("1 page"));
    QCOMPARE(input.result.facts[1].title, QStringLiteral("Content"));

    // An invalid value fills nothing
    pdf::PDFAppToolResultInput untouched;
    untouched.title = QStringLiteral("Title");
    pdf::PDFAppPrepareFacts().fill(&untouched);
    QCOMPARE(untouched.title, QStringLiteral("Title"));
    facts.fill(nullptr);
}

void AppToolPrepareViewsTest::factsOfTheRun()
{
    // FX13c (R13c-5, R13a-12, the owner's decisions of 2026-12-20): r1.8 is made from the data of the run of the core -
    // the keys of PDFDocumentToolPrepareScans (their one home), its counts of source pages, the row "Not changed" and the
    // notes of the run (the flags of DATA_NOTES), never from the forecast. The data are written by hand as the header
    // declares them: 2 pages prepared, 1 of them split, 1 page the write left as it is, labels renumbered.
    using Tool = pdf::PDFDocumentToolPrepareScans;
    using Note = Tool::Note;
    pdf::PDFDocumentToolResult result;
    result.data.insert(QLatin1String(Tool::DATA_PREPARED_PAGES), 2);
    result.data.insert(QLatin1String(Tool::DATA_STRAIGHTENED_PAGES), 1);
    result.data.insert(QLatin1String(Tool::DATA_SPLIT_PAGES), 1);
    result.data.insert(QLatin1String(Tool::DATA_CROPPED_PAGES), 0);
    result.data.insert(QLatin1String(Tool::DATA_NOT_CHANGED_PAGES), 1);
    result.data.insert(QLatin1String(Tool::DATA_PAGE_COUNT), 5);
    result.data.insert(QLatin1String(Tool::DATA_LABELS_RENUMBERED), true);
    result.data.insert(QLatin1String(Tool::DATA_NOTES), QJsonArray({ Tool::getNoteName(Note::DeskewRefused), Tool::getNoteName(Note::TextOutsideCrop),
                                                                     Tool::getNoteName(Note::DestinationsToFirstHalf), Tool::getNoteName(Note::LabelsRenumbered) }));

    const pdf::PDFAppPrepareFacts facts = pdf::PDFAppPrepareFacts::fromResult(result);
    QVERIFY(facts.isValid());
    QCOMPARE(facts.getNotChangedPages(), 1);
    QCOMPARE(facts.getRunNotes(), Tool::Notes(Note::DeskewRefused | Note::TextOutsideCrop | Note::DestinationsToFirstHalf | Note::LabelsRenumbered));

    pdf::PDFAppToolResultInput input;
    facts.fill(&input);
    QCOMPARE(input.title, QStringLiteral("2 pages prepared – the document has 5 pages"));

    // The notes of the run, in the order of the enumeration (the renumbered labels are the row Content)
    QCOMPARE(input.subtitle, QStringLiteral("Nothing has been written yet – choose what to do with the result. Text outside the cropped area stays in the file. "
                                            "A page whose content is not balanced was not straightened. Bookmarks and links to a split page lead to its first half."));
    QStringList rows;
    for (const pdf::PDFDocumentToolFact& fact : input.result.facts)
    {
        rows << fact.id + QStringLiteral(": ") + fact.title + QStringLiteral(" = ") + fact.value;
    }
    QCOMPARE(rows, QStringList({ QStringLiteral("straightened: Straightened = 1 page"), QStringLiteral("split: Split = 1 spread → 2 pages"),
                                 QStringLiteral("notChanged: Not changed = 1 page"), QStringLiteral("content: Content = Not re-encoded · page labels renumbered") }));

    // Without notes and with every page changed: no note, no row "Not changed"
    result.data.insert(QLatin1String(Tool::DATA_NOT_CHANGED_PAGES), 0);
    result.data.remove(QLatin1String(Tool::DATA_NOTES));
    pdf::PDFAppToolResultInput plain;
    pdf::PDFAppPrepareFacts::fromResult(result).fill(&plain);
    QCOMPARE(plain.subtitle, QStringLiteral("Nothing has been written yet – choose what to do with the result."));
    QCOMPARE(plain.result.facts.size(), size_t(3));

    // Every sentence of the notes the dialog can show, alone
    QCOMPARE(pdf::PDFAppPrepareFacts::getRunNotesText(Tool::Notes(Note::AnnotationsNotRotated) | Note::TextOutsideCrop),
             QStringLiteral("Annotations of the straightened pages were not rotated; text outside the cropped area stays in the file."));
    QCOMPARE(pdf::PDFAppPrepareFacts::getRunNotesText(Note::TaggedPageNotSplit), QStringLiteral("A tagged page was left whole."));
    QCOMPARE(pdf::PDFAppPrepareFacts::getRunNotesText(Note::LayerNotRemovable), QStringLiteral("A page whose text layer from PDF4QT was changed by another tool was left as it is."));
    QCOMPARE(pdf::PDFAppPrepareFacts::getRunNotesText(Note::TextLayerPagesSkipped), QStringLiteral("The changed pages with a text layer from PDF4QT were left as they are."));
    QCOMPARE(pdf::PDFAppPrepareFacts::getRunNotesText(Note::SignedDocumentChanged), QStringLiteral("The signatures of the document do not cover the changed pages."));
    QVERIFY(pdf::PDFAppPrepareFacts::getRunNotesText(Tool::Notes(Note::TextLayersRemoved) | Note::LabelsRenumbered).isEmpty());
}

void AppToolPrepareViewsTest::tableTellsTheDetectionNote()
{
    // R13a-14 (b), (c): the column Warnings tells the sentence of the detection of a page (its text and its tooltip, after
    // the warnings): a page too large to analyze (with "Detection failed"), a page with a /UserUnit above 1 (no warning
    // of its own); a page without a note shows its warnings only
    PrepareViewsTestSession session(nullptr);
    setFramePages(&session);
    const QString tooLarge = pdf::PDFScanPreparationSession::getTooLargeDetectionText();
    const QString userUnit = pdf::PDFScanPreparationSession::getUserUnitDetectionText();
    QVERIFY(!tooLarge.isEmpty() && !userUnit.isEmpty());
    session.facts[0].isDetected = false;
    session.facts[0].warnings = quint32(pdf::PDFScanPreparationWarning::DetectionFailed);
    session.facts[0].detectionNote = tooLarge;
    session.facts[1].detectionNote = userUnit;
    pdf::PDFAppPrepareTableView* view = new pdf::PDFAppPrepareTableView(&session, nullptr);
    PDFAppPrepareTableModel* model = view->getModel();

    const QModelIndex failed = model->index(model->getRow(0), PDFAppPrepareTableModel::WarningsColumn);
    QCOMPARE(model->data(failed).toString(), QStringLiteral("Detection failed; ") + tooLarge);
    QCOMPARE(model->data(failed, Qt::ToolTipRole).toString(), pdf::PDFAppPlainText::toToolTip(QStringLiteral("Detection failed; ") + tooLarge));

    // The class of such a page does not come: a screen reader hears "not detected", "not detected yet" only of a page
    // that was not asked for (O7, R14b-3)
    const QModelIndex failedClass = model->index(model->getRow(0), PDFAppPrepareTableModel::ClassColumn);
    QCOMPARE(model->data(failedClass, Qt::AccessibleTextRole).toString(), QStringLiteral("not detected"));
    session.facts[3].isDetected = false;
    const quint32 warnings = std::exchange(session.facts[3].warnings, 0);
    QCOMPARE(model->data(model->index(model->getRow(3), PDFAppPrepareTableModel::ClassColumn), Qt::AccessibleTextRole).toString(), QStringLiteral("not detected yet"));
    session.facts[3].isDetected = true;
    session.facts[3].warnings = warnings;
    const QModelIndex scaled = model->index(model->getRow(1), PDFAppPrepareTableModel::WarningsColumn);
    QCOMPARE(model->data(scaled).toString(), userUnit);
    QCOMPARE(model->data(scaled, Qt::ToolTipRole).toString(), pdf::PDFAppPlainText::toToolTip(userUnit));
    const QModelIndex annotations = model->index(model->getRow(2), PDFAppPrepareTableModel::WarningsColumn);
    QCOMPARE(model->data(annotations).toString(), QStringLiteral("Annotations are not rotated"));
    QVERIFY(!model->data(model->index(model->getRow(3), PDFAppPrepareTableModel::WarningsColumn), Qt::ToolTipRole).isValid());
    retireAndFlush(view);
}

void AppToolPrepareViewsTest::runNotesLeaveTheCertificationToTheDialog()
{
    // FX13d (notes of r1.8): a removed certification is told by the warning of the shared result dialog - it reads the
    // same result (PDFAppToolResultWriter::isCertificationRemoved: "Only a copy without the certification and the
    // signatures") - so the notes line names neither the certification nor the signatures; without a certification the
    // run is saved incrementally and the signatures' note stays
    using Tool = pdf::PDFDocumentToolPrepareScans;
    using Note = Tool::Note;
    pdf::PDFDocumentToolResult result;
    result.data.insert(QLatin1String(Tool::DATA_PREPARED_PAGES), 1);
    result.data.insert(QLatin1String(Tool::DATA_PAGE_COUNT), 3);
    result.data.insert(QLatin1String(Tool::DATA_NOTES), QJsonArray({ Tool::getNoteName(Note::DeskewRefused), Tool::getNoteName(Note::CertificationRemoved), Tool::getNoteName(Note::SignedDocumentChanged) }));
    pdf::PDFDocMDPPermissions::addCertificationRemoved(&result, 1);
    QVERIFY(pdf::PDFAppToolResultWriter::isCertificationRemoved(pdf::PDFDocumentToolOutputTraits(), &result));

    pdf::PDFAppToolResultInput input;
    pdf::PDFAppPrepareFacts::fromResult(result).fill(&input);
    QCOMPARE(input.subtitle, QStringLiteral("Nothing has been written yet – choose what to do with the result. A page whose content is not balanced was not straightened."));
    QVERIFY(pdf::PDFAppPrepareFacts::getRunNotesText(Note::CertificationRemoved).isEmpty());
    QVERIFY(pdf::PDFAppPrepareFacts::getRunNotesText(Tool::Notes(Note::CertificationRemoved) | Note::SignedDocumentChanged).isEmpty());
    QCOMPARE(pdf::PDFAppPrepareFacts::getRunNotesText(Note::SignedDocumentChanged), QStringLiteral("The signatures of the document do not cover the changed pages."));
}

void AppToolPrepareViewsTest::resultSaysTheLayerPage()
{
    // FX13c (R13a-14 a): the result view of a changed page with a text layer from PDF4QT says that its preview is the
    // page without that layer (the session renders it so; the answer of r1.7 decides the write); another page does not
    PrepareViewsTestSession session(nullptr);
    session.setPages(3);
    session.facts[1].isChanged = true;
    session.facts[1].isCropped = true;
    session.facts[1].warnings = quint32(pdf::PDFScanPreparationWarning::OwnTextLayer);
    session.facts[2].isCropped = true;
    session.facts[2].isChanged = true;

    pdf::PDFAppPrepareResultView* view = new pdf::PDFAppPrepareResultView(&session, nullptr);
    view->resize(600, 400);
    view->show();
    view->setCurrentPage(1);
    processEvents();
    QCOMPARE(view->getSentenceText(), QStringLiteral("Rendered from the really prepared document: page 2 cropped. %1").arg(pdf::PDFAppPrepareResultView::getLayerPageText()));
    QCOMPARE(pdf::PDFAppPrepareResultView::getLayerPageText(),
             QStringLiteral("The output pages are shown without the text layer from PDF4QT; \"Prepare Pages\" asks whether to remove it or to leave this page as it is."));
    view->setCurrentPage(2);
    processEvents();
    QCOMPARE(view->getSentenceText(), QStringLiteral("Rendered from the really prepared document: page 3 cropped."));
    retireAndFlush(view);
}

// ------------------------------------------------------------------------------------------ the orders of deletion

void AppToolPrepareViewsTest::deletionTableWhileEditing()
{
    PrepareViewsTestSession session(nullptr);
    setFramePages(&session);
    QWidget* host = new QWidget();
    host->resize(800, 500);
    pdf::PDFAppPrepareTableView* view = new pdf::PDFAppPrepareTableView(&session, host);
    QVBoxLayout* layout = new QVBoxLayout(host);
    layout->addWidget(view);
    host->show();
    view->setCurrentPage(2);
    processEvents();
    view->getTree()->setFocus();
    QTest::keyClick(view->getTree(), Qt::Key_F2);
    QPointer<pdf::PDFDoubleSpinBox> editor = view->getTree()->findChild<pdf::PDFDoubleSpinBox*>(QStringLiteral("prepareTableSkewEditor"));
    QVERIFY(editor);
    editor->setValue(3.0);
    QSignalSpy current(view, &pdf::PDFAppPrepareTableView::currentPageChanged);

    // Retired with the cell edited: the editor may commit when the focus leaves it (PDFDeferredDeletion, step 5) -
    // then only its own value; afterwards nothing is written and the signals of the session reach nothing
    QPointer<pdf::PDFAppPrepareTableView> guard(view);
    pdf::PDFDeferredDeletion::retire(view);
    const int writes = session.writes;
    QVERIFY(writes == 0 || (writes == 1 && session.settings[2].deskewAngle == 3.0));
    Q_EMIT session.pageChanged(2);
    Q_EMIT session.pagesChanged();
    session.newRevision();
    processEvents();
    pdf::PDFDeferredDeletion::flush();
    QVERIFY(!guard && !editor);
    QCOMPARE(session.writes, writes);
    QCOMPARE(current.count(), 0);
    retireAndFlush(host);
}

void AppToolPrepareViewsTest::deletionResultWhileAwaiting()
{
    PrepareViewsTestSession session(nullptr);
    session.setPages(4);
    QWidget* host = new QWidget();
    host->resize(600, 400);
    pdf::PDFAppPrepareResultView* view = new pdf::PDFAppPrepareResultView(&session, host);
    QVBoxLayout* layout = new QVBoxLayout(host);
    layout->addWidget(view);
    host->show();
    view->setCurrentPage(1);
    processEvents();
    QCOMPARE(session.previewRequests.size(), size_t(1));

    // The host (the canvas of the tool) retired while the render is awaited: canceled once, the answer reaches nothing
    QPointer<pdf::PDFAppPrepareResultView> guard(view);
    pdf::PDFDeferredDeletion::retire(host);
    QCOMPARE(*session.cancelPreviews, 1);
    Q_EMIT session.previewFinished(session.createPreview(1));
    Q_EMIT session.pageChanged(1);
    processEvents();
    pdf::PDFDeferredDeletion::flush();
    QVERIFY(!guard);
    QCOMPARE(session.previewRequests.size(), size_t(1));
}

void AppToolPrepareViewsTest::deletionQuestionOpen()
{
    PrepareViewsTestSession session(nullptr);
    session.setPages(3);
    session.layerPages = { 1 };
    QWidget* host = new QWidget();
    host->show();
    QPointer<pdf::PDFAppPrepareLayerQuestion> question = pdf::PDFAppPrepareLayerQuestion::ask(&session, pdf::PDFOCRDocumentFacts(), host);
    QSignalSpy answered(question.data(), &pdf::PDFAppPrepareLayerQuestion::answered);
    QPointer<pdf::PDFAppDocumentChoiceDialog> dialog = question->getDialog();
    QVERIFY(dialog);

    // The parent (the page of the tool) retired with the question open: the dialog goes, no answer at all
    pdf::PDFDeferredDeletion::retire(host);

    // A question asked of the closed parent shows no dialog and answers nothing
    QPointer<pdf::PDFAppPrepareLayerQuestion> late = pdf::PDFAppPrepareLayerQuestion::ask(&session, pdf::PDFOCRDocumentFacts(), host);
    QSignalSpy lateAnswered(late.data(), &pdf::PDFAppPrepareLayerQuestion::answered);
    QVERIFY(!late->getDialog());
    for (const pdf::PDFAppDocumentChoiceDialog* shown : host->findChildren<pdf::PDFAppDocumentChoiceDialog*>())
    {
        QVERIFY(!shown->isVisible());
    }

    session.newRevision();
    processEvents();
    pdf::PDFDeferredDeletion::flush();
    QVERIFY(!question && !dialog && !late);
    QCOMPARE(answered.count(), 0);
    QCOMPARE(lateAnswered.count(), 0);
}

void AppToolPrepareViewsTest::deletionInsideSessionSignals()
{
    PrepareViewsTestSession session(nullptr);
    setFramePages(&session);
    QWidget* host = new QWidget();
    host->resize(900, 700);
    QVBoxLayout* layout = new QVBoxLayout(host);

    // A receiver of the session before the views retires them inside the emissions (the page of the tool closing)
    QPointer<pdf::PDFAppPrepareTableView> table;
    QPointer<pdf::PDFAppPrepareResultView> result;
    QObject context;
    connect(&session, &pdf::PDFScanPreparationSession::pageChanged, &context, [&table]() { pdf::PDFDeferredDeletion::retire(table.data()); });
    connect(&session, &pdf::PDFScanPreparationSession::previewFinished, &context, [&result]() { pdf::PDFDeferredDeletion::retire(result.data()); });
    table = new pdf::PDFAppPrepareTableView(&session, host);
    result = new pdf::PDFAppPrepareResultView(&session, host);
    layout->addWidget(table);
    layout->addWidget(result);
    host->show();
    table->setCurrentPage(2);
    result->setCurrentPage(2);
    processEvents();
    QCOMPARE(session.previewRequests.size(), size_t(1));
    QSignalSpy tableStatus(table.data(), &pdf::PDFAppPrepareTableView::statusTextChanged);

    // pageChanged of the current page retires the table inside the emission; the result view still asks again
    Q_EMIT session.pageChanged(2);
    QVERIFY(table && pdf::PDFDeferredDeletion::isRetired(table.data()));
    processEvents();
    QCOMPARE(session.previewRequests.size(), size_t(2));

    // previewFinished retires the result view inside the emission: the awaited render is canceled, nothing is shown
    Q_EMIT session.previewFinished(session.createPreview(1));
    QVERIFY(result && pdf::PDFDeferredDeletion::isRetired(result.data()));
    QCOMPARE(result->getShownPictureCount(), 0);
    QCOMPARE(*session.cancelPreviews, 1);
    Q_EMIT session.pageChanged(2);
    session.newRevision();
    processEvents();
    pdf::PDFDeferredDeletion::flush();
    QVERIFY(!table && !result);
    QCOMPARE(session.previewRequests.size(), size_t(2));
    QCOMPARE(tableStatus.count(), 0);
    retireAndFlush(host);
}

void AppToolPrepareViewsTest::deletionSessionFirst()
{
    PrepareViewsTestSession* session = new PrepareViewsTestSession(nullptr);
    setFramePages(session);
    session->layerPages = { 6 };
    const std::shared_ptr<int> cancelPreviews = session->cancelPreviews;
    QWidget* host = new QWidget();
    host->resize(900, 700);
    QVBoxLayout* layout = new QVBoxLayout(host);
    pdf::PDFAppPrepareTableView* table = new pdf::PDFAppPrepareTableView(session, host);
    pdf::PDFAppPrepareResultView* result = new pdf::PDFAppPrepareResultView(session, host);
    layout->addWidget(table);
    layout->addWidget(result);
    host->show();
    table->setCurrentPage(2);
    result->setCurrentPage(2);
    processEvents();
    QPointer<pdf::PDFAppPrepareLayerQuestion> question = pdf::PDFAppPrepareLayerQuestion::ask(session, pdf::PDFOCRDocumentFacts(), host);
    QSignalSpy answered(question.data(), &pdf::PDFAppPrepareLayerQuestion::answered);
    QVERIFY(question->getDialog());

    // The session deleted before the pieces: the question answers Cancel, the views stay usable and ask nothing
    delete session;
    processEvents();
    QCOMPARE(answered.count(), 1);
    QCOMPARE(answered.at(0).at(0).value<pdf::PDFAppPrepareLayerQuestion::Answer>(), pdf::PDFAppPrepareLayerQuestion::Answer::Cancel);
    QVERIFY(table->getModel()->data(table->getModel()->index(0, 0)).toString().isEmpty());
    QVERIFY(!table->getModel()->setData(table->getModel()->index(0, PDFAppPrepareTableModel::AppliedSkewColumn), 1.0));
    table->getModel()->sort(PDFAppPrepareTableModel::ClassColumn, Qt::AscendingOrder);
    result->setCurrentPage(3);
    processEvents();
    QCOMPARE(result->getState(), pdf::PDFAppPrepareResultView::State::Empty);
    table->update();
    result->update();
    processEvents();

    // Then the pieces go: the result view awaits nothing of the deleted session
    const int canceled = *cancelPreviews;
    retireAndFlush(host);
    QCOMPARE(*cancelPreviews, canceled);
    QVERIFY(!question);
}

QTEST_MAIN(AppToolPrepareViewsTest)

#include "tst_apptoolprepareviewstest.moc"
