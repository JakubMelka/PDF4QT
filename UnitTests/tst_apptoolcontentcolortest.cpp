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

// Edit Content, stage E4 (colors and print), the GUI: the card Fill and stroke of every color space (the menu of the
// spaces, the fields of the components, Convert with its notice, the spot colors, the row Pattern... of the service of
// the patterns, the arrow keys of a swatch row) and the card Print production. The context of each test has its own
// registry (the stack, the cards of Fill and stroke and Transparency, Print production) over a page written by hand;
// the expected values come from the content of the page, ISO 32000-2 (8.6, 10.4.2, 8.6.7, 8.6.5.8) and the frames
// (-menus-color-space, -color-converted, -color-spot, -print-production), never from a run.

#include "appdocumentfixture.h"
#include "contenttestdocuments.h"

#include "pdfappeditcontentcards.h"
#include "pdfappeditcontentcards_appearance.h"
#include "pdfappeditcontentcards_color.h"
#include "pdfappeditcontentcards_production.h"
#include "pdfappeditcontentcontext.h"
#include "pdfappeditcontentregistry.h"
#include "pdfappeditcontentselection.h"

#include "pdfcms.h"
#include "pdfcomponentbuttons.h"
#include "pdfcomponentsections.h"
#include "pdfdeferreddeletion.h"
#include "pdffluentwidgets.h"

#include "pdfcontentdisplay.h"
#include "pdfcontenteditsession.h"
#include "pdfcontentstate.h"
#include "pdfcontenttext.h"
#include "pdfcontentundostack.h"
#include "pdfdocumentbuilder.h"

#include <QApplication>
#include <QCheckBox>
#include <QLineEdit>
#include <QMenu>
#include <QSignalSpy>
#include <QStandardItemModel>
#include <QtTest>

#include <memory>

using Context = pdf::PDFAppEditContentContext;
using Registry = pdf::PDFAppEditContentRegistry;
using Stack = pdf::PDFAppEditContentCardStack;
using CardIds = pdf::PDFAppEditContentCardIds;
using D = pdftest::ContentTestDocuments;

/// The service of the patterns of the test (package P43 is not in the registry of this test): two choices, records
/// the choice
class ContentColorTestPatternService : public pdf::PDFAppEditContentPatternService
{
public:
    explicit ContentColorTestPatternService(QObject* parent) : pdf::PDFAppEditContentPatternService(parent) { }

    virtual std::vector<pdf::PDFAppEditContentPatternChoice> getChoices(bool isStroking) const override
    {
        Q_UNUSED(isStroking);
        pdf::PDFAppEditContentPatternChoice tiling;
        tiling.id = QStringLiteral("pattern:P1");
        tiling.title = QStringLiteral("Tiling pattern 1");
        pdf::PDFAppEditContentPatternChoice shading;
        shading.id = QStringLiteral("new:axial");
        shading.title = QStringLiteral("New axial shading");
        shading.isSeparated = true;
        return { tiling, shading };
    }

    virtual void choose(const QString& choiceId, bool isStroking) override
    {
        chosen.push_back(std::make_pair(choiceId, isStroking));
    }

    virtual QString getPaintLabel(const pdf::PDFContentNodeReference& node, bool isStroking) const override
    {
        Q_UNUSED(node);
        Q_UNUSED(isStroking);
        return QStringLiteral("Tiling pattern 1");
    }

    virtual QPixmap getPaintSwatch(const pdf::PDFContentNodeReference& node, bool isStroking, const QSize& size, qreal devicePixelRatio) const override
    {
        Q_UNUSED(node);
        Q_UNUSED(isStroking);
        Q_UNUSED(size);
        Q_UNUSED(devicePixelRatio);
        return QPixmap();
    }

    std::vector<std::pair<QString, bool>> chosen;
};

class ContentColorTestPatternEntry : public pdf::PDFAppEditContentServiceEntry
{
public:
    virtual QString getId() const override { return QString::fromLatin1(pdf::PDFAppEditContentServiceIds::PATTERNS); }
    virtual QObject* createService(pdf::PDFAppEditContentContext* context, QObject* parent) const override
    {
        Q_UNUSED(context);
        return new ContentColorTestPatternService(parent);
    }
};

/// A color management of the tests (derived from the generic one): its transformColorSpace answers 0.5 for every
/// component of the output (a result, which can be worked out by hand), or refuses every transform (as a color management
/// refuses a profile it cannot open)
class ContentColorTestCms : public pdf::PDFCMSGeneric
{
public:
    /// \param isNamed The device profiles have names (PDFCMS::getDeviceProfileName): "Test Gray", "Test RGB", "Test CMYK"
    explicit ContentColorTestCms(bool isConverting, bool isNamed = false) : m_isConverting(isConverting), m_isNamed(isNamed) { }

    virtual QString getDeviceProfileName(ColorSpaceType type) const override
    {
        if (!m_isNamed)
        {
            return QString();
        }
        switch (type)
        {
            case ColorSpaceType::DeviceGray:
                return QStringLiteral("Test Gray");
            case ColorSpaceType::DeviceRGB:
                return QStringLiteral("Test RGB");
            case ColorSpaceType::DeviceCMYK:
                return QStringLiteral("Test CMYK");
            default:
                return QString();
        }
    }

    virtual bool transformColorSpace(const ColorSpaceTransformParams& params) const override
    {
        if (!m_isConverting)
        {
            return false;
        }
        pdf::PDFColorBuffer output = params.output;
        for (size_t i = 0; i < output.size(); ++i)
        {
            output[i] = 0.5f;
        }
        return true;
    }

private:
    bool m_isConverting = true;
    bool m_isNamed = false;
};

/// One test: the registry of the cards of the colors, a context over the document and the stack (shown offscreen)
class ContentColorSetup
{
public:
    explicit ContentColorSetup(pdf::PDFDocumentPointer document, bool hasPatternService = false, pdf::PDFCMSPointer cms = pdf::PDFCMSPointer())
    {
        pdf::PDFAppEditContentCardStack::registerParts(&registry);
        pdf::PDFAppEditContentAppearanceCards::registerParts(&registry);
        pdf::PDFAppEditContentColorCards::registerParts(&registry);
        pdf::PDFAppEditContentProductionCards::registerParts(&registry);
        if (hasPatternService)
        {
            registry.addService(std::make_unique<ContentColorTestPatternEntry>());
        }
        context = new Context(std::move(document), std::move(cms), &registry, nullptr);
    }

    ~ContentColorSetup()
    {
        if (stack)
        {
            pdf::PDFDeferredDeletion::retire(stack.data());
        }
        if (context)
        {
            pdf::PDFDeferredDeletion::retire(context.data());
        }
        pdf::PDFDeferredDeletion::flush();
    }

    bool open()
    {
        QSignalSpy loaded(context.data(), &Context::containerChanged);
        context->setPage(0);
        if (!context->getContainer() && !loaded.wait(15000 * pdftest::AppDocumentFixture::getTimeoutFactor()))
        {
            return false;
        }
        stack = new Stack(context, nullptr);
        stack->resize(320, 1200);
        stack->show();
        return context->getContainer() != nullptr;
    }

    bool settle()
    {
        for (int i = 0; i < 20 && stack && stack->isRebuildScheduled(); ++i)
        {
            QCoreApplication::processEvents();
        }
        QCoreApplication::processEvents();
        return stack && !stack->isRebuildScheduled();
    }

    template<typename T>
    T* find(const QString& objectName) const
    {
        return stack ? stack->findChild<T*>(objectName) : nullptr;
    }

    /// Selects the nodes and lets the stack build its cards
    bool select(const std::vector<pdf::PDFContentNodeReference>& nodes)
    {
        context->getSelection()->setNodes(nodes);
        return settle();
    }

    size_t undoCount() const { return context->getSession()->getUndoStack()->getCount(); }

    std::vector<pdf::PDFContentNodeReference> nodes(pdf::PDFContentNodeKind kind) const { return D::findNodeReferences(context->getContainer(), kind); }

    pdf::PDFContentDisplayState state(const pdf::PDFContentNodeReference& node) const
    {
        return pdf::PDFContentDisplay::getDisplayState(*context->getContainer(), node.node, pdf::PDFContentDisplayContext()).value_or(pdf::PDFContentDisplayState());
    }

    pdf::PDFComboBox* fillSpace() const { return find<pdf::PDFComboBox>(QStringLiteral("editContentFillSpace")); }
    pdf::PDFDoubleSpinBox* fillValue(int index) const { return find<pdf::PDFDoubleSpinBox>(QStringLiteral("editContentFillValue%1").arg(index)); }
    pdf::PDFColorSwatch* fillSwatch(int index) const { return find<pdf::PDFColorSwatch>(QStringLiteral("editContentFillSwatch%1").arg(index)); }

    /// The texts of the items of the combo box without the separators (a caption is an item, which is not enabled)
    static QStringList itemTexts(const pdf::PDFComboBox* combo)
    {
        QStringList texts;
        for (int i = 0; i < combo->count(); ++i)
        {
            if (combo->itemData(i, Qt::AccessibleDescriptionRole).toString() != QLatin1String("separator"))
            {
                texts << combo->itemText(i);
            }
        }
        return texts;
    }

    /// FX28: the status text of the parts, as the status bar shows it while the tool Select is idle, and over the tools
    QString idleStatus() const { return context->getPartStatusText(true); }
    QString toolStatus() const { return context->getPartStatusText(false); }

    /// FX28: gives the focus to a widget of the active window
    static bool focusOn(QWidget* widget)
    {
        if (!widget)
        {
            return false;
        }
        widget->setFocus(Qt::TabFocusReason);
        QCoreApplication::processEvents();
        return widget->hasFocus() || widget->isAncestorOf(QApplication::focusWidget());
    }

    /// Chooses the item of the text as the user does (activated)
    static bool choose(pdf::PDFComboBox* combo, const QString& text)
    {
        const int index = combo->findText(text);
        if (index < 0)
        {
            return false;
        }
        combo->setCurrentIndex(index);
        Q_EMIT combo->activated(index);
        return true;
    }

    Registry registry;
    QPointer<Context> context;
    QPointer<Stack> stack;
};

class AppToolContentColorTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    // The card Fill and stroke
    void spaceMenuGroups();
    void profileColorFields();
    void labAndIndexedFields();
    void spotChoiceSetsTint();
    void deviceChoiceConverts();
    void mixedSpaces();
    void patternRowOfService();
    void arrowKeysMoveFocusOnly();
    void spaceTakesTheColor();

    // The card Print production
    void productionValues();
    void productionMixed();
    void productionCommands();

    // The fix wave after the reviews R20 / R21
    void spaceComboKeysOpenList();
    void spaceComboAfterRefusal();
    void patternMenuShowsSpace();
    void swatchModifiedArrows();
    void conversionNoticeColorManaged();
    void conversionNoticeRefusedByCms();
    void productionCalloutAndKnockout();
    void pageSwatchesInOwnSpace();
    void patternComboLabel();
    void inheritedColor();

    // The last fixes of stage E4
    void textOfMoreColorsConverted();
    void profileTitleNamesDeviceProfile();

    // FX28: the status bar describes what the user works with right now (the frames 7 - 13)
    void statusOfPaintRows();
    void statusAfterConversion();
    void statusOfTransparencyAndProduction();

private:
    static QByteArray iccProfile(const QByteArray& description)
    {
        QByteArray data(128, '\0');
        const QByteArray text = description + '\0';
        auto bigEndian = [](quint32 value)
        {
            QByteArray result(4, '\0');
            result[0] = char((value >> 24) & 0xFF);
            result[1] = char((value >> 16) & 0xFF);
            result[2] = char((value >> 8) & 0xFF);
            result[3] = char(value & 0xFF);
            return result;
        };
        data += bigEndian(1);
        data += QByteArray("desc") + bigEndian(144) + bigEndian(quint32(12 + text.size()));
        data += QByteArray("desc") + bigEndian(0) + bigEndian(quint32(text.size())) + text;
        return data;
    }

    /// A page with \p content and /ColorSpace << /ICA [/ICCBased "A profile" N 3] /ICB [/ICCBased "B profile" N 3]
    /// /SP [/Separation /PANTONE#20286#20C /DeviceCMYK x -> (0, x, x, 0)] /LAB [/Lab, default /Range] /IDX [/Indexed
    /// /DeviceRGB 3 ...] >>, /ExtGState << /G1 << /op true /OPM 1 >> >>, /Font << /F1 Helvetica >>
    static pdf::PDFDocumentPointer createDocument(const QByteArray& content, pdf::PDFObjectReference* iccB = nullptr, pdf::PDFObject* separation = nullptr)
    {
        pdf::PDFObject separationObject = D::createArrayObject({ pdf::PDFObject::createName("Separation"), pdf::PDFObject::createName("PANTONE 286 C"), pdf::PDFObject::createName("DeviceCMYK"),
                                                                 D::createDictionaryObject({ { "FunctionType", pdf::PDFObject::createInteger(2) },
                                                                                            { "Domain", D::createIntegerArrayObject({ 0, 1 }) },
                                                                                            { "C0", D::createIntegerArrayObject({ 0, 0, 0, 0 }) },
                                                                                            { "C1", D::createIntegerArrayObject({ 0, 1, 1, 0 }) },
                                                                                            { "N", pdf::PDFObject::createInteger(1) } }) });
        if (separation)
        {
            *separation = separationObject;
        }

        return pdf::PDFDocumentPointer(new pdf::PDFDocument(D::createDocument(content, [&](pdf::PDFDocumentBuilder* builder)
        {
            const pdf::PDFObject a = D::addObject(builder, D::createArrayObject({ pdf::PDFObject::createName("ICCBased"),
                                                                                  D::addStreamObject(builder, { { "N", pdf::PDFObject::createInteger(3) } }, iccProfile("A profile")) }));
            const pdf::PDFObject b = D::addObject(builder, D::createArrayObject({ pdf::PDFObject::createName("ICCBased"),
                                                                                  D::addStreamObject(builder, { { "N", pdf::PDFObject::createInteger(3) } }, iccProfile("B profile")) }));
            if (iccB)
            {
                *iccB = b.getReference();
            }
            const QByteArray table("\x00\x00\x00\xFF\x00\x00\x00\xFF\x00\x00\x00\xFF", 12);
            pdf::PDFDictionaryBuilder resources;
            resources.addEntry(pdf::PDFInplaceOrMemoryString("ColorSpace"), D::createDictionaryObject({
                { "ICA", a }, { "ICB", b }, { "SP", separationObject },
                { "LAB", D::createArrayObject({ pdf::PDFObject::createName("Lab"), D::createDictionaryObject({ { "WhitePoint", D::createNumberArrayObject({ 0.9505, 1.0, 1.089 }) } }) }) },
                { "IDX", D::createArrayObject({ pdf::PDFObject::createName("Indexed"), pdf::PDFObject::createName("DeviceRGB"), pdf::PDFObject::createInteger(3), pdf::PDFObject::createString(table) }) } }));
            resources.addEntry(pdf::PDFInplaceOrMemoryString("ExtGState"), D::createDictionaryObject({ { "G1", D::createDictionaryObject({ { "op", pdf::PDFObject::createBool(true) },
                                                                                                                                          { "OPM", pdf::PDFObject::createInteger(1) } }) } }));
            resources.addEntry(pdf::PDFInplaceOrMemoryString("Font"), D::createDictionaryObject({ { "F1", D::addStandardFontObject(builder, "Helvetica") } }));
            return resources;
        })));
    }
};

// ---------------------------------------------------------------------------------------------------------------------
//  The card Fill and stroke
// ---------------------------------------------------------------------------------------------------------------------

void AppToolContentColorTest::spaceMenuGroups()
{
    // The frame -menus-color-space: the captions Device, Profiles in the document, Spot colors (not enabled) with their
    // spaces - the profiles and the spots of the resources of the page by their labels (the description of a profile,
    // the colorant), no Indexed (pdfcontentcolor.h, contract 1) - and no row Pattern... without the service of P43
    ContentColorSetup setup(createDocument("0 0 1 rg 10 10 50 30 re f\n"));
    QVERIFY(setup.open());
    QVERIFY(setup.select(setup.nodes(pdf::PDFContentNodeKind::Path)));

    pdf::PDFComboBox* space = setup.fillSpace();
    QVERIFY(space);
    QCOMPARE(ContentColorSetup::itemTexts(space), QStringList({ QStringLiteral("Device"), QStringLiteral("DeviceGray"), QStringLiteral("DeviceRGB"), QStringLiteral("DeviceCMYK"),
                                                                QStringLiteral("Profiles in the document"), QStringLiteral("A profile"), QStringLiteral("B profile"), QStringLiteral("Lab"),
                                                                QStringLiteral("Spot colors"), QStringLiteral("PANTONE 286 C") }));
    QCOMPARE(space->currentText(), QStringLiteral("DeviceRGB"));
    for (const QString& caption : { QStringLiteral("Device"), QStringLiteral("Profiles in the document"), QStringLiteral("Spot colors") })
    {
        const QStandardItemModel* model = qobject_cast<const QStandardItemModel*>(space->model());
        QVERIFY(model && !model->item(space->findText(caption))->isEnabled());
    }
}

void AppToolContentColorTest::profileColorFields()
{
    // A color of the profile "B profile" (/N 3, no /Range: every component 0 ... 1) is shown in percent - 25, 50, 75 - with
    // the letters of its RGB alternate; G typed as 60 is one SetColor (one undo step) with (0.25, 0.6, 0.75) in the same
    // space object
    pdf::PDFObjectReference iccB;
    ContentColorSetup setup(createDocument("/ICB cs 0.25 0.5 0.75 scn 10 10 50 30 re f\n", &iccB));
    QVERIFY(setup.open());
    const std::vector<pdf::PDFContentNodeReference> paths = setup.nodes(pdf::PDFContentNodeKind::Path);
    QVERIFY(setup.select(paths));

    QCOMPARE(setup.fillSpace()->currentText(), QStringLiteral("B profile"));
    const double expected[] = { 25.0, 50.0, 75.0 };
    for (int i = 0; i < 3; ++i)
    {
        QVERIFY(setup.fillValue(i) && !setup.fillValue(i)->isHidden());
        QCOMPARE(setup.fillValue(i)->value(), expected[i]);
        QCOMPARE(setup.fillValue(i)->getDisplaySuffix(), QStringLiteral("%"));
    }
    QVERIFY(setup.fillValue(3)->isHidden());

    const size_t count = setup.undoCount();
    pdf::PDFDoubleSpinBox* field = setup.fillValue(1);
    field->setFocus();
    QTest::keyClick(field, Qt::Key_A, Qt::ControlModifier);
    QTest::keyClicks(field, QStringLiteral("60"));
    QTest::keyClick(field, Qt::Key_Return);
    QCOMPARE(setup.undoCount(), count + 1);
    const pdf::PDFContentDisplayState state = setup.state(paths[0]);
    QVERIFY(state.fillColor.isOverridden);
    QVERIFY(state.fillColor.value.deviceSpace.isEmpty());
    QCOMPARE(state.fillColor.value.colorSpaceObject, pdf::PDFObject::createReference(iccB));
    QCOMPARE(state.fillColor.value.components, std::vector<pdf::PDFReal>({ 0.25, 0.6, 0.75 }));
}

void AppToolContentColorTest::labAndIndexedFields()
{
    // Lab: its numbers, never percent - L* 0 ... 100, a* and b* by the default /Range -100 ... 100; Indexed: one integer
    // 0 ... hival (3), shown as the index of the content
    ContentColorSetup setup(createDocument("/LAB cs 50 -20 30 scn 10 10 50 30 re f\n/IDX cs 2 scn 100 10 50 30 re f\n"));
    QVERIFY(setup.open());
    const std::vector<pdf::PDFContentNodeReference> paths = setup.nodes(pdf::PDFContentNodeKind::Path);
    QCOMPARE(paths.size(), size_t(2));

    QVERIFY(setup.select({ paths[0] }));
    const double lab[] = { 50.0, -20.0, 30.0 };
    for (int i = 0; i < 3; ++i)
    {
        QCOMPARE(setup.fillValue(i)->value(), lab[i]);
        QVERIFY(setup.fillValue(i)->getDisplaySuffix().isEmpty());
    }
    QCOMPARE(setup.fillValue(0)->maximum(), 100.0);
    QCOMPARE(setup.fillValue(1)->minimum(), -100.0);
    QCOMPARE(setup.fillValue(2)->maximum(), 100.0);

    QVERIFY(setup.select({ paths[1] }));
    QCOMPARE(setup.fillSpace()->currentText(), QStringLiteral("Indexed (4 color(s))"));
    QCOMPARE(setup.fillValue(0)->value(), 2.0);
    QCOMPARE(setup.fillValue(0)->decimals(), 0);
    QCOMPARE(setup.fillValue(0)->maximum(), 3.0);
    QVERIFY(setup.fillValue(1)->isHidden());
}

void AppToolContentColorTest::spotChoiceSetsTint()
{
    // Choosing a spot color is no conversion: SetColor with the initial tint 1.00 (contract 2), one undo step; the field
    // Tint shows 100 %, the note says the alternate color - the tint transform x -> (0, x, x, 0) at 1: 0.00 · 1.00 · 1.00 ·
    // 0.00 (the frame -color-spot)
    pdf::PDFObject separation;
    ContentColorSetup setup(createDocument("0 0 1 rg 10 10 50 30 re f\n", nullptr, &separation));
    QVERIFY(setup.open());
    const std::vector<pdf::PDFContentNodeReference> paths = setup.nodes(pdf::PDFContentNodeKind::Path);
    QVERIFY(setup.select(paths));

    const size_t count = setup.undoCount();
    QVERIFY(ContentColorSetup::choose(setup.fillSpace(), QStringLiteral("PANTONE 286 C")));
    QCOMPARE(setup.undoCount(), count + 1);
    const pdf::PDFContentDisplayState state = setup.state(paths[0]);
    QCOMPARE(state.fillColor.value.colorSpaceObject, separation);
    QCOMPARE(state.fillColor.value.components, std::vector<pdf::PDFReal>({ 1.0 }));

    QVERIFY(setup.settle());
    QCOMPARE(setup.fillSpace()->currentText(), QStringLiteral("PANTONE 286 C"));
    QCOMPARE(setup.fillValue(0)->value(), 100.0);
    pdf::PDFLabel* note = setup.find<pdf::PDFLabel>(QStringLiteral("editContentFillAndStrokeNote"));
    QVERIFY(note);
    QCOMPARE(note->text(), QStringLiteral("Spot color (Separation) with the alternate DeviceCMYK 0.00 · 1.00 · 1.00 · 0.00. The editing view draws it by its alternate color; Preview "
                                          "shows the separation."));
}

void AppToolContentColorTest::deviceChoiceConverts()
{
    // DeviceRGB for a CMYK fill (0.1, 0.2, 0.3, 0.4): one ConvertColor, ISO 32000-2, 10.4.2 (the color management of the
    // test is off) - (1 - min(1, 0.1 + 0.4), ...) = (0.5, 0.4, 0.3); the notice of the frame -color-converted with the
    // texts for the color management off
    ContentColorSetup setup(createDocument("0.1 0.2 0.3 0.4 k 10 10 50 30 re f\n"));
    QVERIFY(setup.open());
    const std::vector<pdf::PDFContentNodeReference> paths = setup.nodes(pdf::PDFContentNodeKind::Path);
    QVERIFY(setup.select(paths));
    QSignalSpy notices(setup.context.data(), &Context::noticeRequested);

    const size_t count = setup.undoCount();
    QVERIFY(ContentColorSetup::choose(setup.fillSpace(), QStringLiteral("DeviceRGB")));
    QCOMPARE(setup.undoCount(), count + 1);
    const pdf::PDFContentDisplayState state = setup.state(paths[0]);
    QCOMPARE(state.fillColor.value.deviceSpace, QByteArray("DeviceRGB"));
    QCOMPARE(state.fillColor.value.components, std::vector<pdf::PDFReal>({ 0.5, 0.4, 0.3 }));

    QCOMPARE(notices.count(), 1);
    const pdf::PDFAppEditContentNoticeRequest notice = notices.at(0).at(0).value<pdf::PDFAppEditContentNoticeRequest>();
    QCOMPARE(notice.id, QStringLiteral("convert-color"));
    QCOMPARE(notice.kind, pdf::PDFAppEditContentNoticeRequest::Kind::Event);
    QCOMPARE(notice.title, QStringLiteral("Converted from DeviceCMYK"));
    // Frame 9 (-color-converted) names the values of a device space by its colorants: "Undo restores the CMYK values."
    // (R21-12; the row asserted "the DeviceCMYK values" of the code before)
    QCOMPARE(notice.text, QStringLiteral("The color management is off: the color was converted by the formulas of the PDF standard. Undo restores the CMYK values."));

    // Frame 9: no note under the card after the conversion (R21-12)
    pdf::PDFLabel* note = setup.find<pdf::PDFLabel>(QStringLiteral("editContentFillAndStrokeNote"));
    QVERIFY(note && note->isHidden());

    // Undo restores the CMYK values (the override is gone)
    setup.context->getSession()->undo();
    QVERIFY(!setup.state(paths[0]).fillColor.isOverridden);
}

void AppToolContentColorTest::mixedSpaces()
{
    // A fill in DeviceRGB and one in the profile: the combo box shows Mixed, no value fields (as since stage E1)
    ContentColorSetup setup(createDocument("0 0 1 rg 10 10 50 30 re f\n/ICB cs 0.25 0.5 0.75 scn 100 10 50 30 re f\n"));
    QVERIFY(setup.open());
    QVERIFY(setup.select(setup.nodes(pdf::PDFContentNodeKind::Path)));
    QVERIFY(setup.fillSpace()->isMixed());
    QVERIFY(!setup.fillValue(0)->isVisibleTo(setup.stack));
}

void AppToolContentColorTest::patternRowOfService()
{
    // With the service of the patterns the menu ends with "Pattern…" after a separator (the frame -menus-color-space);
    // the row opens the choices of the service in a menu, a choice reaches the service from the event loop (fill: not
    // stroking)
    ContentColorSetup setup(createDocument("0 0 1 rg 10 10 50 30 re f\n"), true);
    QVERIFY(setup.open());
    QVERIFY(setup.select(setup.nodes(pdf::PDFContentNodeKind::Path)));
    pdf::PDFComboBox* space = setup.fillSpace();
    QCOMPARE(ContentColorSetup::itemTexts(space).constLast(), QStringLiteral("Pattern…"));
    QCOMPARE(space->itemData(space->count() - 2, Qt::AccessibleDescriptionRole).toString(), QStringLiteral("separator"));

    ContentColorTestPatternService* service = dynamic_cast<ContentColorTestPatternService*>(setup.context->getService(QString::fromLatin1(pdf::PDFAppEditContentServiceIds::PATTERNS)));
    QVERIFY(service);
    QVERIFY(ContentColorSetup::choose(space, QStringLiteral("Pattern…")));
    QMenu* menu = setup.stack->window()->findChild<QMenu*>(QStringLiteral("editContentFillPatternMenu"));
    if (!menu)
    {
        for (QWidget* widget : QApplication::topLevelWidgets())
        {
            menu = widget->objectName() == QLatin1String("editContentFillPatternMenu") ? qobject_cast<QMenu*>(widget) : menu;
        }
    }
    QVERIFY(menu);
    QCOMPARE(menu->actions().size(), 3);       // the tiling pattern, a separator, the new shading
    menu->actions().constLast()->trigger();
    QVERIFY(service->chosen.empty());           // the choice runs from the event loop
    QTRY_COMPARE(service->chosen.size(), size_t(1));
    QCOMPARE(service->chosen.front().first, QStringLiteral("new:axial"));
    QCOMPARE(service->chosen.front().second, false);
}

void AppToolContentColorTest::arrowKeysMoveFocusOnly()
{
    // The owner, 2026-12-05: an arrow key on a focused swatch moves the focus only - no command, the undo stack and the
    // color of the object stay. A page of one color: eight swatches, the blue of the page and the seven standard colors;
    // the second line holds the eighth. Right: swatch 1, Left: swatch 0, Down: swatch 7 (the line below), Up: swatch 0,
    // End: swatch 7, Home: swatch 0
    ContentColorSetup setup(createDocument("0 0 1 rg 10 10 50 30 re f\n"));
    QVERIFY(setup.open());
    const std::vector<pdf::PDFContentNodeReference> paths = setup.nodes(pdf::PDFContentNodeKind::Path);
    QVERIFY(setup.select(paths));
    setup.stack->activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(setup.stack));

    const size_t count = setup.undoCount();
    setup.fillSwatch(0)->setFocus();
    QVERIFY(setup.fillSwatch(0)->hasFocus());
    struct Step
    {
        Qt::Key key;
        int target;
    };
    const Step steps[] = { { Qt::Key_Right, 1 }, { Qt::Key_Left, 0 }, { Qt::Key_Down, 7 }, { Qt::Key_Up, 0 }, { Qt::Key_End, 7 }, { Qt::Key_Home, 0 } };
    for (const Step& step : steps)
    {
        QTest::keyClick(QApplication::focusWidget(), step.key);
        QVERIFY2(setup.fillSwatch(step.target)->hasFocus(), qPrintable(QString::number(step.target)));
        QCOMPARE(setup.undoCount(), count);
    }
    QVERIFY(!setup.state(paths[0]).fillColor.isOverridden);
    QVERIFY(setup.fillSwatch(0)->isSelected());
}

void AppToolContentColorTest::spaceTakesTheColor()
{
    // Space and Enter on a focused swatch take its color: one command each (the swatches of the blue page: blue, black,
    // white, red #ff3b30, ...; the third one is the standard white, the fourth the standard red). Each key in a context of
    // its own: two changes of one paint within the merge interval are one undo step (a dragged value)
    for (const Qt::Key key : { Qt::Key_Space, Qt::Key_Return })
    {
        ContentColorSetup setup(createDocument("0 0 1 rg 10 10 50 30 re f\n"));
        QVERIFY(setup.open());
        const std::vector<pdf::PDFContentNodeReference> paths = setup.nodes(pdf::PDFContentNodeKind::Path);
        QVERIFY(setup.select(paths));
        setup.stack->activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(setup.stack));

        const size_t count = setup.undoCount();
        const int target = key == Qt::Key_Space ? 2 : 3;
        setup.fillSwatch(0)->setFocus();
        for (int i = 0; i < target; ++i)
        {
            QTest::keyClick(QApplication::focusWidget(), Qt::Key_Right);
        }
        QVERIFY(setup.fillSwatch(target)->hasFocus());
        QCOMPARE(setup.undoCount(), count);
        QTest::keyClick(setup.fillSwatch(target), key);
        QCOMPARE(setup.undoCount(), count + 1);
        const std::vector<pdf::PDFReal> expected = key == Qt::Key_Space ? std::vector<pdf::PDFReal>({ 1.0, 1.0, 1.0 }) : std::vector<pdf::PDFReal>({ 1.0, 59.0 / 255.0, 48.0 / 255.0 });
        QCOMPARE(setup.state(paths[0]).fillColor.value.components, expected);
    }
}

// ---------------------------------------------------------------------------------------------------------------------
//  The card Print production
// ---------------------------------------------------------------------------------------------------------------------

void AppToolContentColorTest::productionValues()
{
    // A path after /G1 (/op true, /OPM 1) and /Perceptual ri: Overprint fill on, stroke off, the mode "Nonzero only", the
    // intent Perceptual; the summary of the collapsed card "Overprint on · Perceptual"; a plain path: "Overprint off ·
    // Relative colorimetric" (the default intent of ISO 32000-2, 8.6.5.8, the main frame); no text - the row Text
    // knockout disabled
    ContentColorSetup setup(createDocument("q /G1 gs /Perceptual ri 10 10 50 30 re f Q 100 10 50 30 re f\n"));
    QVERIFY(setup.open());
    const std::vector<pdf::PDFContentNodeReference> paths = setup.nodes(pdf::PDFContentNodeKind::Path);
    QCOMPARE(paths.size(), size_t(2));

    QVERIFY(setup.select({ paths[0] }));
    pdf::PDFAppEditContentCard* card = setup.stack->getCard(QLatin1String(CardIds::PRINT_PRODUCTION));
    QVERIFY(card);
    QCOMPARE(setup.find<QCheckBox>(QStringLiteral("editContentOverprintFill"))->checkState(), Qt::Checked);
    QCOMPARE(setup.find<QCheckBox>(QStringLiteral("editContentOverprintStroke"))->checkState(), Qt::Unchecked);
    QCOMPARE(setup.find<pdf::PDFComboBox>(QStringLiteral("editContentOverprintMode"))->currentText(), QStringLiteral("Nonzero only"));
    QCOMPARE(setup.find<pdf::PDFComboBox>(QStringLiteral("editContentIntent"))->currentText(), QStringLiteral("Perceptual"));
    // R21-13: the row Text knockout keeps its place for a path (frame 12), disabled - the row asserted a hidden row before
    QCheckBox* knockout = setup.find<QCheckBox>(QStringLiteral("editContentTextKnockout"));
    QVERIFY(knockout && !knockout->isHidden() && !knockout->isEnabled());
    QCOMPARE(card->getSections().front()->getSummaryText(), QStringLiteral("Overprint on · Perceptual"));

    QVERIFY(setup.select({ paths[1] }));
    card = setup.stack->getCard(QLatin1String(CardIds::PRINT_PRODUCTION));
    QCOMPARE(card->getSections().front()->getSummaryText(), QStringLiteral("Overprint off · Relative colorimetric"));
    QCOMPARE(setup.find<pdf::PDFComboBox>(QStringLiteral("editContentOverprintMode"))->currentText(), QStringLiteral("Standard"));
}

void AppToolContentColorTest::productionMixed()
{
    // The two paths of productionValues: every value differs - Mixed (the check box partly checked, the combo boxes
    // Mixed, the summary "Overprint Mixed · Mixed")
    ContentColorSetup setup(createDocument("q /G1 gs /Perceptual ri 10 10 50 30 re f Q 100 10 50 30 re f\n"));
    QVERIFY(setup.open());
    QVERIFY(setup.select(setup.nodes(pdf::PDFContentNodeKind::Path)));
    QCOMPARE(setup.find<QCheckBox>(QStringLiteral("editContentOverprintFill"))->checkState(), Qt::PartiallyChecked);
    QCOMPARE(setup.find<QCheckBox>(QStringLiteral("editContentOverprintStroke"))->checkState(), Qt::Unchecked);
    QVERIFY(setup.find<pdf::PDFComboBox>(QStringLiteral("editContentOverprintMode"))->isMixed());
    QVERIFY(setup.find<pdf::PDFComboBox>(QStringLiteral("editContentIntent"))->isMixed());
    QCOMPARE(setup.stack->getCard(QLatin1String(CardIds::PRINT_PRODUCTION))->getSections().front()->getSummaryText(), QStringLiteral("Overprint Mixed · Mixed"));
}

void AppToolContentColorTest::productionCommands()
{
    // Overprint stroke of a plain path on: one SetProduction (/OP true in the override); the intent Saturation: one more;
    // a text shows the row Text knockout (on by default, ISO 32000-2, 9.3.8), its click sets /TK false
    ContentColorSetup setup(createDocument("10 10 50 30 re f BT /F1 12 Tf 100 100 Td (A) Tj ET\n"));
    QVERIFY(setup.open());
    const std::vector<pdf::PDFContentNodeReference> paths = setup.nodes(pdf::PDFContentNodeKind::Path);
    const std::vector<pdf::PDFContentNodeReference> texts = setup.nodes(pdf::PDFContentNodeKind::TextObject);
    QVERIFY(setup.select(paths));

    const size_t count = setup.undoCount();
    setup.find<QCheckBox>(QStringLiteral("editContentOverprintStroke"))->click();
    QCOMPARE(setup.undoCount(), count + 1);
    std::optional<pdf::PDFContentStateOverride> override = setup.context->getContainer()->getEffectiveOverride(paths[0].node);
    QVERIFY(override && override->properties.count(pdf::PDFContentStateProperty::OverprintStroking));
    QVERIFY(override->properties.at(pdf::PDFContentStateProperty::OverprintStroking).boolean);
    QVERIFY(setup.settle());

    QVERIFY(ContentColorSetup::choose(setup.find<pdf::PDFComboBox>(QStringLiteral("editContentIntent")), QStringLiteral("Saturation")));
    QCOMPARE(setup.undoCount(), count + 2);
    override = setup.context->getContainer()->getEffectiveOverride(paths[0].node);
    QCOMPARE(override->properties.at(pdf::PDFContentStateProperty::RenderingIntent).name, QByteArray("Saturation"));

    QVERIFY(setup.select(texts));
    QCheckBox* knockout = setup.find<QCheckBox>(QStringLiteral("editContentTextKnockout"));
    QVERIFY(knockout && !knockout->isHidden());
    QCOMPARE(knockout->checkState(), Qt::Checked);
    knockout->click();
    QCOMPARE(setup.undoCount(), count + 3);
    override = setup.context->getContainer()->getEffectiveOverride(texts[0].node);
    QVERIFY(override && override->properties.count(pdf::PDFContentStateProperty::TextKnockout));
    QVERIFY(!override->properties.at(pdf::PDFContentStateProperty::TextKnockout).boolean);
}

// ---------------------------------------------------------------------------------------------------------------------
//  The fix wave after the reviews R20 / R21
// ---------------------------------------------------------------------------------------------------------------------

void AppToolContentColorTest::spaceComboKeysOpenList()
{
    // R21-5: Up, Down, Home, End and a typed letter on the closed combo of the color space would choose the neighbor item
    // at once (QComboBox emits activated: a ConvertColor per key press). They open the list instead - no command, the
    // combo shows DeviceRGB, the list is shown
    ContentColorSetup setup(createDocument("0 0 1 rg 10 10 50 30 re f\n"));
    QVERIFY(setup.open());
    QVERIFY(setup.select(setup.nodes(pdf::PDFContentNodeKind::Path)));
    setup.stack->activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(setup.stack));

    pdf::PDFComboBox* space = setup.fillSpace();
    const size_t count = setup.undoCount();
    for (const Qt::Key key : { Qt::Key_Down, Qt::Key_Up, Qt::Key_End, Qt::Key_Home, Qt::Key_D })
    {
        space->setFocus();
        QTest::keyClick(space, key);
        QCoreApplication::processEvents();
        QVERIFY2(space->view()->isVisible(), qPrintable(QString::number(key)));
        space->hidePopup();
        QCoreApplication::processEvents();
        QCOMPARE(setup.undoCount(), count);
        QCOMPARE(space->currentText(), QStringLiteral("DeviceRGB"));
    }
}

void AppToolContentColorTest::spaceComboAfterRefusal()
{
    // R21-4 / R20-5 (3): an ICC profile chosen while the color management is off - ConvertColor refuses (contract 2: "The
    // color management is off: a color cannot be converted into an ICC profile."); the combo shows the space of the
    // object again (DeviceRGB), not the refused one
    ContentColorSetup setup(createDocument("0 0 1 rg 10 10 50 30 re f\n"));
    QVERIFY(setup.open());
    QVERIFY(setup.select(setup.nodes(pdf::PDFContentNodeKind::Path)));
    QSignalSpy refused(setup.context.data(), &Context::commandRefused);
    const size_t count = setup.undoCount();
    QVERIFY(ContentColorSetup::choose(setup.fillSpace(), QStringLiteral("A profile")));
    QCOMPARE(refused.count(), 1);
    QCOMPARE(setup.undoCount(), count);
    QCOMPARE(setup.fillSpace()->currentText(), QStringLiteral("DeviceRGB"));
}

void AppToolContentColorTest::patternMenuShowsSpace()
{
    // R21-4 / R20-5 (4): "Pattern…" opens the choices of the service; the combo keeps showing the space of the object
    // (DeviceRGB) while the menu is open and after it is dismissed without a choice
    ContentColorSetup setup(createDocument("0 0 1 rg 10 10 50 30 re f\n"), true);
    QVERIFY(setup.open());
    QVERIFY(setup.select(setup.nodes(pdf::PDFContentNodeKind::Path)));
    QVERIFY(ContentColorSetup::choose(setup.fillSpace(), QStringLiteral("Pattern…")));
    QCOMPARE(setup.fillSpace()->currentText(), QStringLiteral("DeviceRGB"));

    QMenu* menu = nullptr;
    for (QWidget* widget : QApplication::topLevelWidgets())
    {
        menu = widget->objectName() == QLatin1String("editContentFillPatternMenu") && widget->isVisible() ? qobject_cast<QMenu*>(widget) : menu;
    }
    QVERIFY(menu);
    menu->close();
    QVERIFY(setup.settle());
    QCOMPARE(setup.fillSpace()->currentText(), QStringLiteral("DeviceRGB"));
}

void AppToolContentColorTest::swatchModifiedArrows()
{
    // R20-13: Shift and Ctrl with an arrow on a focused swatch move the focus as a plain arrow - no command (QAbstractButton
    // would click the neighbor of the exclusive group for any modifier)
    ContentColorSetup setup(createDocument("0 0 1 rg 10 10 50 30 re f\n"));
    QVERIFY(setup.open());
    const std::vector<pdf::PDFContentNodeReference> paths = setup.nodes(pdf::PDFContentNodeKind::Path);
    QVERIFY(setup.select(paths));
    setup.stack->activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(setup.stack));

    const size_t count = setup.undoCount();
    setup.fillSwatch(0)->setFocus();
    QTest::keyClick(QApplication::focusWidget(), Qt::Key_Right, Qt::ShiftModifier);
    QVERIFY(setup.fillSwatch(1)->hasFocus());
    QTest::keyClick(QApplication::focusWidget(), Qt::Key_Right, Qt::ControlModifier);
    QVERIFY(setup.fillSwatch(2)->hasFocus());
    QTest::keyClick(QApplication::focusWidget(), Qt::Key_Left, Qt::ShiftModifier | Qt::ControlModifier);
    QVERIFY(setup.fillSwatch(1)->hasFocus());
    QCOMPARE(setup.undoCount(), count);
    QVERIFY(!setup.state(paths[0]).fillColor.isOverridden);
}

void AppToolContentColorTest::conversionNoticeColorManaged()
{
    // R20-14, frame 9: the notice says who converted, as the command tells it - the color management of the test answers
    // 0.5 for every component: DeviceCMYK (0.1, 0.2, 0.3, 0.4) -> DeviceRGB (0.5, 0.5, 0.5), the profiles of its device
    // spaces, the intent of the object (/RelativeColorimetric ri)
    ContentColorSetup setup(createDocument("/RelativeColorimetric ri 0.1 0.2 0.3 0.4 k 10 10 50 30 re f\n"), false, pdf::PDFCMSPointer(new ContentColorTestCms(true)));
    QVERIFY(setup.open());
    const std::vector<pdf::PDFContentNodeReference> paths = setup.nodes(pdf::PDFContentNodeKind::Path);
    QVERIFY(setup.select(paths));
    QSignalSpy notices(setup.context.data(), &Context::noticeRequested);

    QVERIFY(ContentColorSetup::choose(setup.fillSpace(), QStringLiteral("DeviceRGB")));
    QCOMPARE(setup.state(paths[0]).fillColor.value.components, std::vector<pdf::PDFReal>({ 0.5, 0.5, 0.5 }));
    QCOMPARE(notices.count(), 1);
    const pdf::PDFAppEditContentNoticeRequest notice = notices.at(0).at(0).value<pdf::PDFAppEditContentNoticeRequest>();
    QCOMPARE(notice.title, QStringLiteral("Converted from DeviceCMYK"));
    QCOMPARE(notice.text, QStringLiteral("The color was converted from the DeviceCMYK profile of the color management to the DeviceRGB profile of the color management by the "
                                         "color management with the Relative colorimetric intent. Undo restores the CMYK values."));
}

void AppToolContentColorTest::conversionNoticeRefusedByCms()
{
    // R20-14: a color management, which refuses the transform (it is on - not the generic one), converts nothing: the
    // formulas of ISO 32000-2, 10.4.2 give (1 - min(1, 0.1 + 0.4), ...) = (0.5, 0.4, 0.3), and the notice says that the
    // color management could not convert (not "it is off")
    ContentColorSetup setup(createDocument("0.1 0.2 0.3 0.4 k 10 10 50 30 re f\n"), false, pdf::PDFCMSPointer(new ContentColorTestCms(false)));
    QVERIFY(setup.open());
    const std::vector<pdf::PDFContentNodeReference> paths = setup.nodes(pdf::PDFContentNodeKind::Path);
    QVERIFY(setup.select(paths));
    QSignalSpy notices(setup.context.data(), &Context::noticeRequested);

    QVERIFY(ContentColorSetup::choose(setup.fillSpace(), QStringLiteral("DeviceRGB")));
    QCOMPARE(setup.state(paths[0]).fillColor.value.components, std::vector<pdf::PDFReal>({ 0.5, 0.4, 0.3 }));
    QCOMPARE(notices.count(), 1);
    QCOMPARE(notices.at(0).at(0).value<pdf::PDFAppEditContentNoticeRequest>().text,
             QStringLiteral("The color management could not convert the color: it was converted by the formulas of the PDF standard. Undo restores the CMYK values."));
}

void AppToolContentColorTest::productionCalloutAndKnockout()
{
    // R21-7: the callout says what the code does (the Preview renders by PDFTransparencyRenderer, which draws the text
    // knockout of 9.3.8 - UnitTestsTransparencyRenderer, textKnockout - and simulates the overprint by the option
    // Simulate overprint); R21-13: for a path the row Text knockout keeps its place, disabled,
    // with the default of the graphics state (TK true, ISO 32000-2, 8.4.1) and the reason as its tooltip
    ContentColorSetup setup(createDocument("10 10 50 30 re f\n"));
    QVERIFY(setup.open());
    QVERIFY(setup.select(setup.nodes(pdf::PDFContentNodeKind::Path)));
    QWidget* callout = setup.find<QWidget>(QStringLiteral("editContentProductionCallout"));
    QVERIFY(callout);
    bool hasText = false;
    for (const QLabel* label : callout->findChildren<QLabel*>())
    {
        hasText = hasText || label->text() == QStringLiteral("Overprint and text knockout change how inks mix on paper. Preview in the toolbar shows the text knockout, "
                                                             "and the overprint when Simulate overprint is on.");
    }
    QVERIFY(hasText);

    QCheckBox* knockout = setup.find<QCheckBox>(QStringLiteral("editContentTextKnockout"));
    QVERIFY(knockout && !knockout->isHidden() && !knockout->isEnabled());
    QCOMPARE(knockout->checkState(), Qt::Checked);
    QCOMPARE(knockout->toolTip(), QStringLiteral("Text knockout applies to text only."));
}

void AppToolContentColorTest::pageSwatchesInOwnSpace()
{
    // P41's rest: the swatches are the colors of the page in their own spaces - the fill of the profile "B profile"
    // (0.25, 0.5, 0.75) is the first swatch, named by its profile; a click gives the DeviceRGB path that color in that
    // space (one SetColor with the space object), not a device color
    pdf::PDFObjectReference iccB;
    ContentColorSetup setup(createDocument("/ICB cs 0.25 0.5 0.75 scn 10 10 50 30 re f\n0 0 1 rg 100 10 50 30 re f\n", &iccB));
    QVERIFY(setup.open());
    const std::vector<pdf::PDFContentNodeReference> paths = setup.nodes(pdf::PDFContentNodeKind::Path);
    QCOMPARE(paths.size(), size_t(2));
    QVERIFY(setup.select({ paths[1] }));

    pdf::PDFColorSwatch* swatch = setup.fillSwatch(0);
    QVERIFY(swatch && !swatch->isHidden());
    QVERIFY(swatch->toolTip().startsWith(QStringLiteral("B profile ")));
    const size_t count = setup.undoCount();
    swatch->click();
    QCOMPARE(setup.undoCount(), count + 1);
    const pdf::PDFContentDisplayState state = setup.state(paths[1]);
    QCOMPARE(state.fillColor.value.colorSpaceObject, pdf::PDFObject::createReference(iccB));
    QCOMPARE(state.fillColor.value.components, std::vector<pdf::PDFReal>({ 0.25, 0.5, 0.75 }));
}

void AppToolContentColorTest::patternComboLabel()
{
    // R21-14, frame 6 and the frames-against-the-plan item 5: the combo of a pattern fill says "Pattern"; the kind and
    // the name of the pattern are its tooltip (the label of the service)
    pdf::PDFDocumentPointer document(new pdf::PDFDocument(D::createDocument("/Pattern cs /P1 scn 10 10 50 30 re f\n", [&](pdf::PDFDocumentBuilder* builder)
    {
        const pdf::PDFObject pattern = D::addStreamObject(builder, { { "PatternType", pdf::PDFObject::createInteger(1) }, { "PaintType", pdf::PDFObject::createInteger(1) },
                                                                     { "TilingType", pdf::PDFObject::createInteger(1) }, { "BBox", D::createIntegerArrayObject({ 0, 0, 10, 10 }) },
                                                                     { "XStep", pdf::PDFObject::createInteger(10) }, { "YStep", pdf::PDFObject::createInteger(10) },
                                                                     { "Resources", D::createDictionaryObject(D::DictionaryEntries()) } },
                                                          QByteArray("0 0 5 5 re f"));
        pdf::PDFDictionaryBuilder resources;
        resources.addEntry(pdf::PDFInplaceOrMemoryString("Pattern"), D::createDictionaryObject({ { "P1", pattern } }));
        return resources;
    })));
    ContentColorSetup setup(document, true);
    QVERIFY(setup.open());
    QVERIFY(setup.select(setup.nodes(pdf::PDFContentNodeKind::Path)));
    QCOMPARE(setup.fillSpace()->currentText(), QStringLiteral("Pattern"));
    QCOMPARE(setup.fillSpace()->toolTip(), QStringLiteral("Tiling pattern 1"));
}

void AppToolContentColorTest::inheritedColor()
{
    // P41's rest, contract 3 of pdfcontentcommands_color.h, the frames-against-the-plan item 18: inside of a form, whose
    // content sets no fill color, the fill is inherited from the place of its use - the combo shows the label
    // "Inherited" where Mixed would stand, no item is current, no value fields; a swatch writes the explicit operator
    // (one command) and the fill is then the device color of the swatch
    pdf::PDFObjectReference form;
    pdf::PDFDocumentPointer document(new pdf::PDFDocument(D::createDocument("0 0 1 rg /Fm0 Do\n", [&](pdf::PDFDocumentBuilder* builder)
    {
        const pdf::PDFObject object = D::addStreamObject(builder, { { "Type", pdf::PDFObject::createName("XObject") }, { "Subtype", pdf::PDFObject::createName("Form") },
                                                                    { "BBox", D::createIntegerArrayObject({ 0, 0, 100, 100 }) } },
                                                         QByteArray("10 10 50 30 re f"));
        form = object.getReference();
        pdf::PDFDictionaryBuilder resources;
        resources.addEntry(pdf::PDFInplaceOrMemoryString("XObject"), D::createDictionaryObject({ { "Fm0", object } }));
        return resources;
    })));
    ContentColorSetup setup(document);
    QVERIFY(setup.open());

    // The form entered as the isolation does it (contract 12): its container loaded, the level set by the context
    const pdf::PDFContentContainerKey formKey = pdf::PDFContentContainerKey::createForm(form);
    pdf::PDFContentEditSession* session = setup.context->getSession();
    if (!session->getContainer(formKey))
    {
        session->requestContainer(formKey);
        QTRY_VERIFY_WITH_TIMEOUT(session->getContainer(formKey) != nullptr, int(15000 * pdftest::AppDocumentFixture::getTimeoutFactor()));
    }
    const std::vector<pdf::PDFContentNodeReference> uses = setup.nodes(pdf::PDFContentNodeKind::FormUse);
    QCOMPARE(uses.size(), size_t(1));
    pdf::PDFAppEditContentIsolationLevel level;
    level.root = pdf::PDFContentNodeReference{ formKey, session->getContainer(formKey)->getRoot()->getId() };
    level.entry = uses.front();
    level.title = QStringLiteral("Fm0");
    setup.context->setIsolationPath({ level });
    QVERIFY(setup.settle());
    QCOMPARE(setup.context->getContainerKey(), formKey);

    const std::vector<pdf::PDFContentNodeReference> paths = setup.nodes(pdf::PDFContentNodeKind::Path);
    QCOMPARE(paths.size(), size_t(1));
    QVERIFY(setup.select(paths));
    pdf::PDFComboBox* space = setup.fillSpace();
    QVERIFY(space);
    QCOMPARE(space->placeholderText(), QStringLiteral("Inherited"));
    QCOMPARE(space->currentIndex(), -1);
    QVERIFY(!setup.fillValue(0)->isVisibleTo(setup.stack));

    // The standard white (the third swatch: the blue of the page is no color of the form, so black, white, ...)
    const size_t count = setup.undoCount();
    pdf::PDFColorSwatch* white = nullptr;
    for (int i = 0; i < 14 && !white; ++i)
    {
        white = setup.fillSwatch(i) && setup.fillSwatch(i)->getColor() == QColor(Qt::white) ? setup.fillSwatch(i) : nullptr;
    }
    QVERIFY(white);
    white->click();
    QCOMPARE(setup.undoCount(), count + 1);
    QVERIFY(setup.settle());
    QCOMPARE(setup.fillSpace()->currentText(), QStringLiteral("DeviceRGB"));
    QVERIFY(setup.fillSpace()->placeholderText().isEmpty());
}

void AppToolContentColorTest::textOfMoreColorsConverted()
{
    // Decision 2 of the last fixes of stage E4 (FX27a's request 1): the card leaves no text out by itself - the core
    // converts a text of more colors show by show, each color from its own space (contract 2), when its writer can
    // rewrite it. "A" red and "B" blue in Helvetica (an editable text: asserted first), DeviceCMYK chosen: ONE
    // ConvertColor, the notice of the conversion without a sentence of kept texts; Undo brings the RGB colors back.
    ContentColorSetup setup(createDocument("BT /F1 12 Tf 100 100 Td 1 0 0 rg (A) Tj 0 0 1 rg (B) Tj ET\n"));
    QVERIFY(setup.open());
    const std::vector<pdf::PDFContentNodeReference> texts = setup.nodes(pdf::PDFContentNodeKind::TextObject);
    QCOMPARE(texts.size(), size_t(1));
    QVERIFY(pdf::PDFContentTextModel::create(*setup.context->getContainer(), texts[0].node).isEditable());
    QVERIFY(setup.select(texts));
    QSignalSpy notices(setup.context.data(), &Context::noticeRequested);

    const size_t count = setup.undoCount();
    QVERIFY(ContentColorSetup::choose(setup.fillSpace(), QStringLiteral("DeviceCMYK")));
    QCOMPARE(setup.undoCount(), count + 1);
    QCOMPARE(notices.count(), 1);
    const pdf::PDFAppEditContentNoticeRequest notice = notices.at(0).at(0).value<pdf::PDFAppEditContentNoticeRequest>();
    QCOMPARE(notice.id, QStringLiteral("convert-color"));
    QCOMPARE(notice.severity, pdf::PDFAppEditContentNoticeRequest::Severity::Information);
    QVERIFY2(!notice.text.contains(QStringLiteral("kept")), qPrintable(notice.text));
    QCOMPARE(notice.title, QStringLiteral("Converted to DeviceCMYK"));
}

void AppToolContentColorTest::profileTitleNamesDeviceProfile()
{
    // The notice of a conversion names the device profile, when the color management gives its name (frame 8: "the
    // output profile Coated FOGRA39"); without a name the profile of the device space as before
    pdf::PDFContentColorProfile profile;
    profile.kind = pdf::PDFContentColorProfile::Kind::DeviceCMYK;
    QCOMPARE(pdf::PDFAppEditContentColorCards::getProfileTitle(profile), QStringLiteral("the DeviceCMYK profile of the color management"));
    profile.name = QStringLiteral("Coated FOGRA39");
    QCOMPARE(pdf::PDFAppEditContentColorCards::getProfileTitle(profile), QStringLiteral("the profile Coated FOGRA39"));
    profile.kind = pdf::PDFContentColorProfile::Kind::Xyz;
    QCOMPARE(pdf::PDFAppEditContentColorCards::getProfileTitle(profile), QStringLiteral("the CIE XYZ values of the color space"));

    // End to end (FX27a: PDFCMS::getDeviceProfileName fills PDFContentColorProfile::name): the color management of the
    // test names its device profiles - DeviceCMYK -> DeviceRGB is "from the profile Test CMYK to the profile Test RGB"
    ContentColorSetup setup(createDocument("/RelativeColorimetric ri 0.1 0.2 0.3 0.4 k 10 10 50 30 re f\n"), false, pdf::PDFCMSPointer(new ContentColorTestCms(true, true)));
    QVERIFY(setup.open());
    QVERIFY(setup.select(setup.nodes(pdf::PDFContentNodeKind::Path)));
    QSignalSpy notices(setup.context.data(), &Context::noticeRequested);
    QVERIFY(ContentColorSetup::choose(setup.fillSpace(), QStringLiteral("DeviceRGB")));
    QCOMPARE(notices.count(), 1);
    const pdf::PDFAppEditContentNoticeRequest notice = notices.at(0).at(0).value<pdf::PDFAppEditContentNoticeRequest>();
    QCOMPARE(notice.text, QStringLiteral("The color was converted from the profile Test CMYK to the profile Test RGB by the color management with the Relative "
                                         "colorimetric intent. Undo restores the CMYK values."));
}

// ---------------------------------------------------------------------------------------------------------------------
//  FX28: the status bar describes what the user works with right now
// ---------------------------------------------------------------------------------------------------------------------

void AppToolContentColorTest::statusOfPaintRows()
{
    // The frames -color-cmyk (7), -menus-color-space (8), -color-spot (10), -fill-and-stroke (13): the focused part of a
    // paint row says its text, with the space of the real object; the focus out of the cards (the canvas, a tab) gives the
    // text of the tool and of the selection back (none of the parts); a gesture of a tool wins (not over the tools)
    {
        ContentColorSetup setup(createDocument("0 0.1 1 0 k 10 10 50 30 re f\n"));
        QVERIFY(setup.open());
        QVERIFY(setup.select(setup.nodes(pdf::PDFContentNodeKind::Path)));
        setup.stack->activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(setup.stack));

        QVERIFY(ContentColorSetup::focusOn(setup.fillValue(1)));
        QCOMPARE(setup.idleStatus(), QStringLiteral("Fill color in DeviceCMYK · pick a document color, type the values or use the eyedropper"));
        QVERIFY(setup.toolStatus().isEmpty());
        QVERIFY(ContentColorSetup::focusOn(setup.fillSwatch(2)));
        QCOMPARE(setup.idleStatus(), QStringLiteral("Fill color in DeviceCMYK · pick a document color, type the values or use the eyedropper"));
        QVERIFY(ContentColorSetup::focusOn(setup.fillSpace()));
        QCOMPARE(setup.idleStatus(), QStringLiteral("Choosing another color space converts the color of the selection"));

        // The stroke is off: its check box says nothing; one paint on - its check box has the text of the paint
        QVERIFY(ContentColorSetup::focusOn(setup.find<QCheckBox>(QStringLiteral("editContentStrokeCheck"))));
        QVERIFY(setup.idleStatus().isEmpty());
        QVERIFY(ContentColorSetup::focusOn(setup.find<QCheckBox>(QStringLiteral("editContentFillCheck"))));
        QCOMPARE(setup.idleStatus(), QStringLiteral("Fill color in DeviceCMYK · pick a document color, type the values or use the eyedropper"));

        // The focus out of the cards (another window: the canvas of the tool)
        QLineEdit other;
        other.show();
        other.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&other));
        QVERIFY(ContentColorSetup::focusOn(&other));
        QVERIFY(setup.idleStatus().isEmpty());
    }
    {
        // A profile by its description, a stroke in DeviceRGB, both paints on (frame 13 on a check box)
        ContentColorSetup setup(createDocument("/ICB cs 0.25 0.5 0.75 scn 1 0 0 RG 10 10 50 30 re B\n"));
        QVERIFY(setup.open());
        QVERIFY(setup.select(setup.nodes(pdf::PDFContentNodeKind::Path)));
        setup.stack->activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(setup.stack));

        QVERIFY(ContentColorSetup::focusOn(setup.fillValue(0)));
        QCOMPARE(setup.idleStatus(), QStringLiteral("Fill color in B profile · pick a document color, type the values or use the eyedropper"));
        QVERIFY(ContentColorSetup::focusOn(setup.find<pdf::PDFDoubleSpinBox>(QStringLiteral("editContentStrokeValue0"))));
        QCOMPARE(setup.idleStatus(), QStringLiteral("Stroke color in DeviceRGB · pick a document color, type the values or use the eyedropper"));
        const QString both = QStringLiteral("Fill and stroke are both on · each has its own color space, swatches and values · the stroke is painted over the fill");
        QVERIFY(ContentColorSetup::focusOn(setup.find<QCheckBox>(QStringLiteral("editContentFillCheck"))));
        QCOMPARE(setup.idleStatus(), both);
        QVERIFY(ContentColorSetup::focusOn(setup.find<QCheckBox>(QStringLiteral("editContentStrokeCheck"))));
        QCOMPARE(setup.idleStatus(), both);
    }
    {
        // A spot color by its colorant
        ContentColorSetup setup(createDocument("/SP cs 0.85 scn 10 10 50 30 re f\n"));
        QVERIFY(setup.open());
        QVERIFY(setup.select(setup.nodes(pdf::PDFContentNodeKind::Path)));
        setup.stack->activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(setup.stack));
        QVERIFY(ContentColorSetup::focusOn(setup.fillValue(0)));
        QCOMPARE(setup.idleStatus(), QStringLiteral("Spot color PANTONE 286 C · the tint is the amount of the ink"));
    }
}

void AppToolContentColorTest::statusAfterConversion()
{
    // The frame -color-converted (9): after a conversion the status bar says it, with the two spaces, until the focus moves
    // to a part with another text, the next command (undo) or the selection changes it; the rebuild of the cards after the
    // conversion keeps it
    ContentColorSetup setup(createDocument("0.1 0.2 0.3 0.4 k 10 10 50 30 re f\n"));
    QVERIFY(setup.open());
    const std::vector<pdf::PDFContentNodeReference> paths = setup.nodes(pdf::PDFContentNodeKind::Path);
    QVERIFY(setup.select(paths));
    setup.stack->activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(setup.stack));
    const QString menu = QStringLiteral("Choosing another color space converts the color of the selection");

    QVERIFY(ContentColorSetup::focusOn(setup.fillSpace()));
    QCOMPARE(setup.idleStatus(), menu);
    QVERIFY(ContentColorSetup::choose(setup.fillSpace(), QStringLiteral("DeviceRGB")));
    QCOMPARE(setup.idleStatus(), QStringLiteral("Color converted from DeviceCMYK to DeviceRGB · Undo restores the CMYK values"));
    QVERIFY(setup.settle());
    QCOMPARE(setup.idleStatus(), QStringLiteral("Color converted from DeviceCMYK to DeviceRGB · Undo restores the CMYK values"));

    // The focus on a value: its own text; back on the menu - the conversion is not told again
    QVERIFY(ContentColorSetup::focusOn(setup.fillValue(0)));
    QCOMPARE(setup.idleStatus(), QStringLiteral("Fill color in DeviceRGB · pick a document color, type the values or use the eyedropper"));
    QVERIFY(ContentColorSetup::focusOn(setup.fillSpace()));
    QCOMPARE(setup.idleStatus(), menu);

    // The next command (undo) ends it
    QVERIFY(ContentColorSetup::choose(setup.fillSpace(), QStringLiteral("DeviceGray")));
    QCOMPARE(setup.idleStatus(), QStringLiteral("Color converted from DeviceRGB to DeviceGray · Undo restores the RGB values"));
    QVERIFY(setup.context->getSession()->undo().has_value());
    QVERIFY(setup.settle());
    QCOMPARE(setup.idleStatus(), menu);

    // A change of the selection ends it
    QVERIFY(ContentColorSetup::choose(setup.fillSpace(), QStringLiteral("DeviceGray")));
    QCOMPARE(setup.idleStatus(), QStringLiteral("Color converted from DeviceRGB to DeviceGray · Undo restores the RGB values"));
    setup.context->getSelection()->setNodes({ });
    QVERIFY(!setup.idleStatus().startsWith(QStringLiteral("Color converted")));
}

void AppToolContentColorTest::statusOfTransparencyAndProduction()
{
    // The frames -transparency (11) and -print-production (12): any part of the card Transparency; the card Print
    // production says the overprint, which is on (the fill: the frame; the stroke and both: texts without a frame), and
    // nothing while both are off. The text follows a command without a move of the focus (the rebuild of the cards).
    ContentColorSetup setup(createDocument("10 10 50 30 re f\n"));
    QVERIFY(setup.open());
    QVERIFY(setup.select(setup.nodes(pdf::PDFContentNodeKind::Path)));
    for (const char* cardId : { CardIds::TRANSPARENCY, CardIds::PRINT_PRODUCTION })
    {
        pdf::PDFAppEditContentCard* card = setup.stack->getCard(QLatin1String(cardId));
        QVERIFY(card && !card->getSections().empty());
        card->getSections().front()->setExpanded(true);
    }
    QVERIFY(setup.settle());
    setup.stack->activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(setup.stack));

    QVERIFY(ContentColorSetup::focusOn(setup.find<pdf::PDFDoubleSpinBox>(QStringLiteral("editContentFillOpacity"))));
    QCOMPARE(setup.idleStatus(), QStringLiteral("Opacity and blend mode of the selection"));
    QVERIFY(ContentColorSetup::focusOn(setup.find<pdf::PDFComboBox>(QStringLiteral("editContentBlendMode"))));
    QCOMPARE(setup.idleStatus(), QStringLiteral("Opacity and blend mode of the selection"));

    QCheckBox* fill = setup.find<QCheckBox>(QStringLiteral("editContentOverprintFill"));
    QCheckBox* stroke = setup.find<QCheckBox>(QStringLiteral("editContentOverprintStroke"));
    QVERIFY(fill && stroke);
    QVERIFY(ContentColorSetup::focusOn(fill));
    QVERIFY(setup.idleStatus().isEmpty());
    fill->click();
    QVERIFY(setup.settle());
    QCOMPARE(setup.idleStatus(), QStringLiteral("Overprint fill is on · not shown while editing · Preview shows the result"));
    stroke->click();
    QVERIFY(setup.settle());
    QCOMPARE(setup.idleStatus(), QStringLiteral("Overprint fill and stroke are on · not shown while editing · Preview shows the result"));
    fill->click();
    QVERIFY(setup.settle());
    QCOMPARE(setup.idleStatus(), QStringLiteral("Overprint stroke is on · not shown while editing · Preview shows the result"));
    stroke->click();
    QVERIFY(setup.settle());
    QVERIFY(setup.idleStatus().isEmpty());
}

QTEST_MAIN(AppToolContentColorTest)

#include "tst_apptoolcontentcolortest.moc"
