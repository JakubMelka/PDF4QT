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

// Edit Content, stage E6, package P62c: the accessibility pass of the tool - the accessible tree of the content, F6
// between the regions, the description and the announcements of the canvas, the keyboard, the focus frame, the names
// of the icon buttons, the cursor rectangle of typing, the cards (the contract 9 of pdfappeditcontentaccessibility.h;
// the rows are named there and in GUI_overhaul/phase2_briefs/pe6_p62c.md). Each row looks at what an assistive tool
// gets - an accessible name, a description, an announcement, the focus widget, a key - and the focus frame at its
// pixels.
//
// The documents are built here: one page [0 0 200 200] with a red rectangle 10 10 50 50, the text "AB" of the Type 3
// font of the test documents (20 pt at 20 120: no system font is asked for) and an image of 2 x 2 pixels at 120 120;
// the full document adds a path in a layer, a tagged path and a use of a form. Expected texts come from the frames
// (pe6_figma_texts.md) and from the sentences of contract 9, never from a run.

#include "appdocumentfixture.h"
#include "apptoolshellfixture.h"
#include "contenttestdocuments.h"

#include "pdfappcontext.h"
#include "pdfappdocument.h"
#include "pdfappdocumenttab.h"
#include "pdfappeditcontentaccessibility.h"
#include "pdfappeditcontentcards.h"
#include "pdfappeditcontentcards_tag.h"
#include "pdfappeditcontentcontext.h"
#include "pdfappeditcontentfind.h"
#include "pdfappeditcontentkeyboard.h"
#include "pdfappeditcontentmenus.h"
#include "pdfappeditcontentnotices.h"
#include "pdfappeditcontentpanels_layers.h"
#include "pdfappeditcontentpanels_objects.h"
#include "pdfappeditcontentpanels_structure.h"
#include "pdfappeditcontentregistry.h"
#include "pdfappeditcontentscene.h"
#include "pdfappeditcontentselection.h"
#include "pdfappeditcontenttextedit.h"
#include "pdfappeditcontenttools.h"
#include "pdfappeditcontentview.h"
#include "pdfapptoolgui_content.h"
#include "pdfapptoolpanelparts.h"
#include "pdfapptooltoolbar.h"
#include "pdfdeferreddeletion.h"
#include "pdfdocumenttoolshell.h"
#include "pdfsettingdefinitions.h"

#include "pdfcomponentpainter.h"
#include "pdffluentwidgets.h"
#include "pdfmessagebox.h"
#include "pdfthemecolors.h"
#include "pdfthememanager.h"
#include "pdfwidgetstyle.h"

#include "pdfcontenteditsession.h"
#include "pdfcontentlayers.h"
#include "pdfcontentstructure.h"
#include "pdfdocumentbuilder.h"

#include <QAbstractButton>
#include <QAbstractItemView>
#include <QAbstractSlider>
#include <QAbstractSpinBox>
#include <QAccessible>
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QContextMenuEvent>
#include <QDir>
#include <QGuiApplication>
#include <QHeaderView>
#include <QInputMethod>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QScrollBar>
#include <QSignalSpy>
#include <QStackedWidget>
#include <QTabBar>
#include <QToolButton>
#include <QTranslator>
#include <QTreeView>
#include <QtTest>

#include <algorithm>
#include <map>
#include <memory>
#include <set>

using Context = pdf::PDFAppEditContentContext;
using GUI = pdf::PDFAppToolGUIContent;
using Access = pdf::PDFAppEditContentAccessibility;
using NodeReference = pdf::PDFContentNodeReference;

/// The tool opened on a document of a row
class AccessibilityTestOpened
{
public:
    pdf::PDFAppDocumentTab* tab = nullptr;
    QPointer<pdf::PDFDocumentToolShell> shell;
    QPointer<GUI> gui;
    QPointer<Context> context;

    bool isValid() const { return tab && shell && gui && context && view(); }
    pdf::PDFAppEditContentView* view() const { return context ? context->getView() : nullptr; }
    pdf::PDFAppEditContentSelection* selection() const { return context ? context->getSelection() : nullptr; }
    pdf::PDFAppEditContentToolController* controller() const { return context ? context->getToolController() : nullptr; }
};

/// A control met by the walk of the row everyControlHasStableUniqueName (pe6_a6_objectnames.md section 5)
class AccessibilityTestControl
{
public:
    const QObject* object = nullptr;    ///< The control (a widget or an action; a control met twice is counted once)
    QString name;           ///< The object name
    QString automationId;   ///< What UI Automation and AT-SPI read (the rule of QAccessibleBridgeUtils::accessibleId)
    QString where;          ///< The class and the nearest named parent (for the messages)
    bool isShown = false;   ///< Shown at the time of the walk (the uniqueness is about the controls shown at once)
};

/// A translator, which changes every text (a prefix): a name built from a text would change with it. Never empty, so
/// its installation and its removal send the change of the language to every widget
class AccessibilityTestTranslator : public QTranslator
{
public:
    virtual bool isEmpty() const override { return false; }

    virtual QString translate(const char* context, const char* sourceText, const char* disambiguation, int n) const override
    {
        Q_UNUSED(context);
        Q_UNUSED(disambiguation);
        Q_UNUSED(n);
        return sourceText ? QStringLiteral("T:") + QString::fromUtf8(sourceText) : QString();
    }
};

/// Helpers of the rows
class AccessibilityTestHelper
{
public:
    AccessibilityTestHelper() = delete;

    using D = pdftest::ContentTestDocuments;

    static constexpr const char* TOOL_ID = "edit.content";

    static int timeout(int milliseconds) { return int(milliseconds * pdftest::AppDocumentFixture::getTimeoutFactor()); }
    static void settle() { pdftest::AppToolShellFixture::settle(); }
    static bool waitFor(const std::function<bool()>& condition) { return pdftest::AppToolShellFixture::waitFor(condition); }

    /// The content of the basic page: the red rectangle, the text "AB" (Type 3: A is a square, B a bar), the image
    static QByteArray basicContent(bool isRotatedText)
    {
        return QByteArrayLiteral("1 0 0 rg 10 10 50 50 re f\n") +
               (isRotatedText ? QByteArrayLiteral("BT /T3 20 Tf 0 1 -1 0 150 30 Tm (AB) Tj ET\n") : QByteArrayLiteral("BT /T3 20 Tf 20 120 Td (AB) Tj ET\n")) +
               QByteArrayLiteral("q 20 0 0 20 120 120 cm /Im1 Do Q\n");
    }

    /// The image 2 x 2 of DeviceRGB
    static pdf::PDFObject addImage(pdf::PDFDocumentBuilder* builder)
    {
        return D::addStreamObject(builder, { { "Type", pdf::PDFObject::createName("XObject") }, { "Subtype", pdf::PDFObject::createName("Image") },
                                             { "Width", pdf::PDFObject::createInteger(2) }, { "Height", pdf::PDFObject::createInteger(2) },
                                             { "ColorSpace", pdf::PDFObject::createName("DeviceRGB") }, { "BitsPerComponent", pdf::PDFObject::createInteger(8) } },
                                  QByteArray("\xFF\x00\x00\x00\xFF\x00\x00\x00\xFF\xFF\xFF\x00", 12));
    }

    /// The basic page (\p isRotatedText: the text turned by 90 degrees, its base line going up the page)
    static pdf::PDFDocument createDocument(bool isRotatedText = false)
    {
        return D::createDocument(basicContent(isRotatedText), [](pdf::PDFDocumentBuilder* builder)
        {
            pdf::PDFDictionaryBuilder resources;
            resources.addEntry(pdf::PDFInplaceOrMemoryString("Font"), D::createDictionaryObject({ { "T3", D::addType3FontObject(builder, D::Type3Variant::Plain) } }));
            resources.addEntry(pdf::PDFInplaceOrMemoryString("XObject"), D::createDictionaryObject({ { "Im1", addImage(builder) } }));
            return resources;
        });
    }

    /// The basic page and: a blue path 150 10 20 20 in the layer "Marks" (/OC /L1, ISO 32000-2 8.11.3.2), a green path
    /// 70 70 20 20 tagged as the paragraph P (MCID 0, 14.7.5), a use of the form /Fm1 (a blue square 0 0 10 10) at 100 60,
    /// an axial shading /Sh1 painted by sh inside the clip 150 150 40 40 (8.7.4.5.3, 8.7.4.2). \p isWithTable: also a
    /// table (14.8.4.8.3, Table 371) Table > TR > [TH, TH, TD] of three squares (MCID 1 - 3) - a cell with two header
    /// cells, whose card Tag repeats its header rows (R36-3)
    static pdf::PDFDocument createFullDocument(bool isWithTable = false)
    {
        std::shared_ptr<pdf::PDFObject> layer = std::make_shared<pdf::PDFObject>();
        const QByteArray table = isWithTable ? QByteArrayLiteral("/TH << /MCID 1 >> BDC 10 180 10 10 re f EMC\n"
                                                                 "/TH << /MCID 2 >> BDC 30 180 10 10 re f EMC\n"
                                                                 "/TD << /MCID 3 >> BDC 50 180 10 10 re f EMC\n") : QByteArray();
        const QByteArray content = basicContent(false) + QByteArrayLiteral("/OC /L1 BDC 0 0 1 rg 150 10 20 20 re f EMC\n"
                                                                           "/P << /MCID 0 >> BDC 0 1 0 rg 70 70 20 20 re f EMC\n"
                                                                           "q 1 0 0 1 100 60 cm /Fm1 Do Q\n"
                                                                           "q 150 150 40 40 re W n /Sh1 sh Q\n") + table;
        return D::createDocumentFromObjects(
            [&content](pdf::PDFDocumentBuilder* builder) { return D::addStreamObject(builder, D::DictionaryEntries(), content); },
            [layer](pdf::PDFDocumentBuilder* builder)
            {
                *layer = D::addObject(builder, D::createDictionaryObject({ { "Type", pdf::PDFObject::createName("OCG") }, { "Name", pdf::PDFObject::createString("Marks") } }));
                const pdf::PDFObject form = D::addStreamObject(builder, { { "Type", pdf::PDFObject::createName("XObject") }, { "Subtype", pdf::PDFObject::createName("Form") },
                                                                          { "BBox", D::createIntegerArrayObject({ 0, 0, 40, 40 }) }, { "Resources", D::createDictionaryObject({ }) } },
                                                               QByteArrayLiteral("0 0 1 rg 0 0 10 10 re f"));
                pdf::PDFDictionaryBuilder resources;
                resources.addEntry(pdf::PDFInplaceOrMemoryString("Font"), D::createDictionaryObject({ { "T3", D::addType3FontObject(builder, D::Type3Variant::Plain) } }));
                resources.addEntry(pdf::PDFInplaceOrMemoryString("XObject"), D::createDictionaryObject({ { "Im1", addImage(builder) }, { "Fm1", form } }));
                resources.addEntry(pdf::PDFInplaceOrMemoryString("Properties"), D::createDictionaryObject({ { "L1", *layer } }));
                const pdf::PDFObject function = D::createDictionaryObject({ { "FunctionType", pdf::PDFObject::createInteger(2) }, { "Domain", D::createIntegerArrayObject({ 0, 1 }) },
                                                                            { "C0", D::createIntegerArrayObject({ 1, 0, 0 }) }, { "C1", D::createIntegerArrayObject({ 0, 0, 1 }) },
                                                                            { "N", pdf::PDFObject::createInteger(1) } });
                const pdf::PDFObject shading = D::addObject(builder, D::createDictionaryObject({ { "ShadingType", pdf::PDFObject::createInteger(2) },
                                                                                                 { "ColorSpace", pdf::PDFObject::createName("DeviceRGB") },
                                                                                                 { "Coords", D::createIntegerArrayObject({ 150, 0, 190, 0 }) },
                                                                                                 { "Function", function } }));
                resources.addEntry(pdf::PDFInplaceOrMemoryString("Shading"), D::createDictionaryObject({ { "Sh1", shading } }));
                return resources;
            },
            [layer, isWithTable](pdf::PDFDocumentBuilder* builder, pdf::PDFObjectReference pageReference)
            {
                // /OCProperties with the one layer on; /StructTreeRoot > P (MCID 0 of the page), /ParentTree [0 [P]]
                builder->mergeTo(builder->getCatalogReference(), D::createDictionaryObject({ { "OCProperties", D::createDictionaryObject({ { "OCGs", D::createArrayObject({ *layer }) },
                    { "D", D::createDictionaryObject({ { "Order", D::createArrayObject({ *layer }) }, { "ON", D::createArrayObject({ *layer }) } }) } }) } }));

                const pdf::PDFObject root = pdf::PDFObject::createReference(builder->addObject(pdf::PDFObject()));
                const pdf::PDFObject page = pdf::PDFObject::createReference(pageReference);
                const pdf::PDFObject paragraph = D::addObject(builder, D::createDictionaryObject({ { "Type", pdf::PDFObject::createName("StructElem") }, { "S", pdf::PDFObject::createName("P") },
                                                                                                   { "P", root }, { "Pg", page },
                                                                                                   { "K", D::createArrayObject({ pdf::PDFObject::createInteger(0) }) } }));
                std::vector<pdf::PDFObject> kids = { paragraph };
                std::vector<pdf::PDFObject> marked = { paragraph };
                if (isWithTable)
                {
                    // Table > TR > [TH, TH, TD], each cell one marked content of the page (MCID 1 - 3)
                    const pdf::PDFObject tableElement = pdf::PDFObject::createReference(builder->addObject(pdf::PDFObject()));
                    const pdf::PDFObject row = pdf::PDFObject::createReference(builder->addObject(pdf::PDFObject()));
                    std::vector<pdf::PDFObject> cells;
                    for (int i = 1; i <= 3; ++i)
                    {
                        cells.push_back(D::addObject(builder, D::createDictionaryObject({ { "Type", pdf::PDFObject::createName("StructElem") },
                                                                                          { "S", pdf::PDFObject::createName(i < 3 ? "TH" : "TD") },
                                                                                          { "P", row }, { "Pg", page },
                                                                                          { "K", D::createArrayObject({ pdf::PDFObject::createInteger(i) }) } })));
                    }
                    builder->setObject(row.getReference(), D::createDictionaryObject({ { "Type", pdf::PDFObject::createName("StructElem") }, { "S", pdf::PDFObject::createName("TR") },
                                                                                       { "P", tableElement }, { "K", D::createArrayObject(cells) } }));
                    builder->setObject(tableElement.getReference(), D::createDictionaryObject({ { "Type", pdf::PDFObject::createName("StructElem") }, { "S", pdf::PDFObject::createName("Table") },
                                                                                                { "P", root }, { "K", D::createArrayObject({ row }) } }));
                    kids.push_back(tableElement);
                    marked.insert(marked.end(), cells.cbegin(), cells.cend());
                }
                const pdf::PDFObject parentTree = D::addObject(builder, D::createDictionaryObject({ { "Nums", D::createArrayObject({ pdf::PDFObject::createInteger(0), D::createArrayObject(marked) }) } }));
                builder->setObject(root.getReference(), D::createDictionaryObject({ { "Type", pdf::PDFObject::createName("StructTreeRoot") }, { "K", D::createArrayObject(kids) },
                                                                                    { "ParentTree", parentTree }, { "ParentTreeNextKey", pdf::PDFObject::createInteger(1) } }));
                builder->mergeTo(pageReference, D::createDictionaryObject({ { "StructParents", pdf::PDFObject::createInteger(0) } }));
                builder->mergeTo(builder->getCatalogReference(), D::createDictionaryObject({ { "MarkInfo", D::createDictionaryObject({ { "Marked", pdf::PDFObject::createBool(true) } }) },
                                                                                             { "StructTreeRoot", root } }));
            });
    }

    /// Writes the document into the folder of the fixture, opens it and the tool (registered by the application since
    /// its release, no setting), waits for the container of the page
    static AccessibilityTestOpened open(pdftest::AppToolShellFixture& fixture, pdf::PDFDocument document, const QString& name)
    {
        AccessibilityTestOpened opened;
        const QString path = QDir(fixture.folder()).absoluteFilePath(name);
        if (!GUI::isContentToolRegistered() || !pdftest::AppDocumentSamples::write(document, path))
        {
            return opened;
        }

        opened.tab = fixture.open(path);
        if (!opened.tab || !waitFor([&opened]() { return opened.tab->getDocument() && opened.tab->getDocument()->isReady(); }))
        {
            return opened;
        }

        opened.shell = fixture.openTool(opened.tab, QString::fromLatin1(TOOL_ID));
        opened.gui = opened.shell ? qobject_cast<GUI*>(opened.shell->getGUI()) : nullptr;
        opened.context = opened.gui ? opened.gui->getEditContext() : nullptr;
        if (opened.context)
        {
            waitFor([&opened]() { return !opened.context || opened.context->getContainer(); });
            settle();
        }
        if (fixture.window)
        {
            fixture.window->activateWindow();
        }
        return opened;
    }

    static void close(AccessibilityTestOpened& opened)
    {
        if (opened.shell)
        {
            opened.shell->close();
            waitFor([&opened]() { return !opened.shell || opened.shell->getState() == pdf::PDFDocumentToolShell::State::Closed; });
        }
        settle();
    }

    /// The objects of a kind on the page, in the order of the content
    static std::vector<NodeReference> nodes(const Context* context, pdf::PDFContentNodeKind kind)
    {
        return D::findNodeReferences(context->getContainer(), kind);
    }

    /// The kind of the objects of a data row ("path", "text", "image", "form", "shading")
    static pdf::PDFContentNodeKind getKind(const QString& selection)
    {
        if (selection == QLatin1String("text"))
        {
            return pdf::PDFContentNodeKind::TextObject;
        }
        if (selection == QLatin1String("image"))
        {
            return pdf::PDFContentNodeKind::Image;
        }
        if (selection == QLatin1String("form"))
        {
            return pdf::PDFContentNodeKind::FormUse;
        }
        if (selection == QLatin1String("shading"))
        {
            return pdf::PDFContentNodeKind::Shading;
        }
        return pdf::PDFContentNodeKind::Path;
    }

    static NodeReference first(const Context* context, pdf::PDFContentNodeKind kind)
    {
        const std::vector<NodeReference> found = nodes(context, kind);
        return found.empty() ? NodeReference() : found.front();
    }

    /// One pixel of the screen is one point of the page, the point 100 100 in the middle of the view: the edges of the
    /// objects of whole points fall on the edges of the pixels
    static void setPixelPerPoint(pdf::PDFAppEditContentView* view)
    {
        view->setZoom(72.0 / view->logicalDpiX());
        view->centerOn(QPointF(100.0, 100.0));
        settle();
    }

    /// The textless buttons below \p root without an accessible name (the name of the property, else the one the
    /// accessible interface gives: a component of the style may name itself); a retired part is skipped
    static QStringList getUnnamedButtons(QWidget* root)
    {
        QStringList unnamed;
        for (QAbstractButton* button : root ? root->findChildren<QAbstractButton*>() : QList<QAbstractButton*>())
        {
            bool isRetired = false;
            for (const QWidget* widget = button; widget && widget != root; widget = widget->parentWidget())
            {
                isRetired = isRetired || pdf::PDFDeferredDeletion::isRetired(widget);
            }
            if (isRetired || !button->text().isEmpty() || !button->isVisibleTo(root))
            {
                continue;
            }
            const QAccessibleInterface* accessible = QAccessible::queryAccessibleInterface(button);
            const QString name = accessible ? accessible->text(QAccessible::Name) : QString();
            if (button->accessibleName().isEmpty() && name.isEmpty())
            {
                // The object name, else the object name of the nearest named parent and the class
                const QWidget* parent = button->parentWidget();
                while (parent && parent->objectName().isEmpty())
                {
                    parent = parent->parentWidget();
                }
                const QString className = QString::fromLatin1(button->metaObject()->className());
                unnamed << (!button->objectName().isEmpty() ? button->objectName() : (parent ? parent->objectName() + QLatin1Char('/') + className : className));
            }
        }
        return unnamed;
    }

    /// The index of the region (keyboard->getRegions) holding the focus widget; -1 = none
    static int getFocusRegion(const std::vector<QWidget*>& regions)
    {
        const QWidget* focus = QApplication::focusWidget();
        for (size_t i = 0; i < regions.size(); ++i)
        {
            if (focus && (focus == regions[i] || regions[i]->isAncestorOf(focus)))
            {
                return int(i);
            }
        }
        return -1;
    }

    /// F6 (or Shift+F6) pressed on the focus widget, the shortcut of the tool reacts
    static void pressF6(bool isBackward)
    {
        QWidget* focus = QApplication::focusWidget();
        if (focus)
        {
            QTest::keyClick(focus, Qt::Key_F6, isBackward ? Qt::ShiftModifier : Qt::NoModifier);
        }
        settle();
    }

    /// A mode change of the row "modeChangeAnnounced": prepares the state before it (not counted) and makes it
    static bool prepareMode(AccessibilityTestOpened& opened, const QString& mode)
    {
        Context* context = opened.context;
        const NodeReference form = first(context, pdf::PDFContentNodeKind::FormUse);
        const NodeReference text = first(context, pdf::PDFContentNodeKind::TextObject);
        if (mode == QLatin1String("isolationOut"))
        {
            context->requestIsolation(form);
            return waitFor([context]() { return !context->getIsolationPath().empty(); }) && (settle(), true);
        }
        if (mode == QLatin1String("typingStarted") || mode == QLatin1String("typingEnded"))
        {
            opened.selection()->setNode(text);
            settle();
            if (mode == QLatin1String("typingEnded"))
            {
                opened.view()->setFocus();
                opened.controller()->activateEditorTool(text);
                settle();
                return pdf::PDFAppEditContentTextEditor::get(context)->isTyping();
            }
            return true;
        }
        if (mode == QLatin1String("previewOff"))
        {
            context->setPreviewActive(true);
            settle();
            return context->isPreviewActive();
        }
        return true;
    }

    static bool changeMode(AccessibilityTestOpened& opened, const QString& mode)
    {
        Context* context = opened.context;
        if (mode == QLatin1String("tool"))
        {
            return opened.controller()->activateTool(QString::fromLatin1(pdf::PDFAppEditContentToolIds::TEXT));
        }
        if (mode == QLatin1String("isolationIn"))
        {
            context->requestIsolation(first(context, pdf::PDFContentNodeKind::FormUse));
            return waitFor([context]() { return !context->getIsolationPath().empty(); });
        }
        if (mode == QLatin1String("isolationOut"))
        {
            context->requestLeaveIsolation(1);
            return waitFor([context]() { return context->getIsolationPath().empty(); });
        }
        if (mode == QLatin1String("typingStarted"))
        {
            opened.view()->setFocus();
            return opened.controller()->activateEditorTool(first(context, pdf::PDFContentNodeKind::TextObject));
        }
        if (mode == QLatin1String("typingEnded"))
        {
            QTest::keyClick(opened.view(), Qt::Key_Escape);
            return true;
        }
        if (mode == QLatin1String("previewOn") || mode == QLatin1String("previewOff"))
        {
            const bool isOn = mode == QLatin1String("previewOn");
            context->setPreviewActive(isOn);
            return context->isPreviewActive() == isOn;
        }
        return false;
    }

    static QStringList getModes()
    {
        return { QStringLiteral("tool"), QStringLiteral("isolationIn"), QStringLiteral("isolationOut"), QStringLiteral("typingStarted"), QStringLiteral("typingEnded"),
                 QStringLiteral("previewOn"), QStringLiteral("previewOff") };
    }

    /// The widgets of a card, which take the focus by Tab, sorted by their places on the screen: row by row from the top
    /// (a widget, whose vertical middle lies in the height of the previous one, is in its row), left to right
    static bool isBefore(const QWidget* card, const QWidget* first, const QWidget* second)
    {
        const QRect a(first->mapTo(card, QPoint()), first->size());
        const QRect b(second->mapTo(card, QPoint()), second->size());
        const bool isSameRow = (b.center().y() >= a.top() && b.center().y() <= a.bottom()) || (a.center().y() >= b.top() && a.center().y() <= b.bottom());
        return isSameRow ? a.left() < b.left() : a.top() < b.top();
    }

    /// Tab from the first focusable widget of the card (in the order of the screen) through the card: the widgets, which
    /// get the focus, until the focus leaves the card (at most 200 steps)
    static std::vector<QWidget*> walkCard(QWidget* card, QWidget* start)
    {
        std::vector<QWidget*> visited;
        start->setFocus(Qt::TabFocusReason);
        QApplication::processEvents();
        for (int i = 0; i < 200; ++i)
        {
            QWidget* focus = QApplication::focusWidget();
            if (!focus || (focus != card && !card->isAncestorOf(focus)) || std::find(visited.cbegin(), visited.cend(), focus) != visited.cend())
            {
                break;
            }
            visited.push_back(focus);
            QTest::keyClick(focus, Qt::Key_Tab);
            QApplication::processEvents();
        }
        return visited;
    }

    /// The editable fields of a widget (the inner line edit of a spin box or of a combo box is its field's)
    static std::vector<QWidget*> getFields(QWidget* root)
    {
        std::vector<QWidget*> fields;
        for (QWidget* widget : root->findChildren<QWidget*>())
        {
            const bool isField = qobject_cast<QLineEdit*>(widget) || qobject_cast<QAbstractSpinBox*>(widget) || qobject_cast<QComboBox*>(widget);
            const QWidget* parent = widget->parentWidget();
            const bool isInner = parent && (qobject_cast<const QAbstractSpinBox*>(parent) || qobject_cast<const QComboBox*>(parent));
            if (isField && !isInner && widget->isVisible() && widget->window() == root->window())
            {
                fields.push_back(widget);
            }
        }
        return fields;
    }

    // ---- the row everyControlHasStableUniqueName (pe6_a6_objectnames.md section 5) ----

    /// The AutomationId of an accessible interface by the rule of QAccessibleBridgeUtils::accessibleId (Qt 6.11.2,
    /// src/gui/accessible/qaccessiblebridgeutils.cpp 75 - 95; a private header of Qt, so written again here): the
    /// identifier, when it is set (it replaces the whole path), else the object names of the interface and of its
    /// parents - the class name for an object without a name - joined by "." (an interface without an object adds
    /// only the dot)
    static QString getAutomationId(QAccessibleInterface* accessible)
    {
        QString result;
        if (!accessible)
        {
            return result;
        }
        result = accessible->text(QAccessible::Identifier);
        if (!result.isEmpty())
        {
            return result;
        }
        for (int depth = 0; accessible && depth < 100; ++depth)
        {
            if (!result.isEmpty())
            {
                result.prepend(QLatin1Char('.'));
            }
            if (const QObject* object = accessible->object())
            {
                const QString name = object->objectName();
                result.prepend(!name.isEmpty() ? name : QString::fromUtf8(object->metaObject()->className()));
            }
            accessible = accessible->parent();
        }
        return result;
    }

    /// "class@nearest named parent" of an object (the messages of the row)
    static QString describe(const QObject* object)
    {
        const QObject* parent = object ? object->parent() : nullptr;
        while (parent && parent->objectName().isEmpty())
        {
            parent = parent->parent();
        }
        return QString::fromLatin1(object ? object->metaObject()->className() : "null") + QLatin1Char('@') + (parent ? parent->objectName() : QString());
    }

    /// Exempt from the walk (section 5.3): Qt's own parts (a name with the prefix qt_ and everything below it, the inner
    /// line edit of a spin box or a combo box, the popup of a combo box, the clear button of a line edit - private
    /// classes of Qt, which no name reaches) and a retired part (a twin, which goes away from the event loop); the
    /// parents are read up to the root of the walk (the tool itself lives in the stacked widget of a tab widget of Qt)
    static bool isExempt(const QWidget* widget, const QWidget* root)
    {
        const QWidget* parent = widget->parentWidget();
        if (qobject_cast<const QLineEdit*>(widget) && parent && (qobject_cast<const QAbstractSpinBox*>(parent) || qobject_cast<const QComboBox*>(parent)))
        {
            return true;
        }
        if (widget->inherits("QLineEditIconButton") || (qobject_cast<const QHeaderView*>(widget) && qobject_cast<const QAbstractItemView*>(parent)))
        {
            // The clear button of a line edit and the header of an item view are made by Qt
            return true;
        }
        for (const QWidget* current = widget; current; current = current->parentWidget())
        {
            if (current->objectName().startsWith(QLatin1String("qt_")) || current->inherits("QComboBoxPrivateContainer") || pdf::PDFDeferredDeletion::isRetired(current))
            {
                return true;
            }
            if (current == root)
            {
                break;
            }
        }
        return false;
    }

    /// A control (section 5.2): what a user or a client operates - buttons, fields, lists, sliders, tab bars, the two
    /// components of segments and of a path, menus, the canvas, and a widget of the canvas, which the mouse operates (it
    /// sets its own cursor: the rulers, whose class is private to its .cpp)
    static bool isControl(const QWidget* widget, const QWidget* canvas)
    {
        return qobject_cast<const QAbstractButton*>(widget) || qobject_cast<const QAbstractSpinBox*>(widget) || qobject_cast<const QComboBox*>(widget) ||
               qobject_cast<const QLineEdit*>(widget) || qobject_cast<const QAbstractItemView*>(widget) || qobject_cast<const QAbstractSlider*>(widget) ||
               qobject_cast<const QTabBar*>(widget) || qobject_cast<const QMenu*>(widget) || widget->inherits("pdf::PDFSegmentedControl") ||
               widget->inherits("pdf::PDFPathBar") || qobject_cast<const pdf::PDFAppEditContentView*>(widget) ||
               (canvas && widget->parentWidget() == canvas && widget->testAttribute(Qt::WA_SetCursor));
    }

    /// The controls of \p root and below it
    static void collectWidgets(QWidget* root, const QWidget* canvas, std::vector<AccessibilityTestControl>* controls)
    {
        if (!root)
        {
            return;
        }
        QList<QWidget*> widgets = root->findChildren<QWidget*>();
        widgets.prepend(root);
        for (QWidget* widget : widgets)
        {
            if (!isControl(widget, canvas) || isExempt(widget, root))
            {
                continue;
            }
            AccessibilityTestControl control;
            control.object = widget;
            control.name = widget->objectName();
            control.automationId = getAutomationId(QAccessible::queryAccessibleInterface(widget));
            control.where = describe(widget);
            control.isShown = widget->isVisible();
            controls->push_back(control);
        }
    }

    /// A menu, its actions (a menu item of an accessible tool is the interface of its action, the child of the menu's
    /// interface) and its submenus (depth at most 8); separators are no controls
    static void collectMenu(QMenu* menu, std::vector<AccessibilityTestControl>* controls, int depth = 0)
    {
        if (!menu || depth > 8)
        {
            return;
        }
        collectWidgets(menu, nullptr, controls);
        QAccessibleInterface* menuAccessible = QAccessible::queryAccessibleInterface(menu);
        for (QAction* action : menu->actions())
        {
            if (action->isSeparator())
            {
                continue;
            }
            QAccessibleInterface* actionAccessible = nullptr;
            for (int i = 0; menuAccessible && i < menuAccessible->childCount(); ++i)
            {
                QAccessibleInterface* child = menuAccessible->child(i);
                actionAccessible = child && child->object() == action ? child : actionAccessible;
            }
            AccessibilityTestControl control;
            control.object = action;
            control.name = action->objectName();
            control.automationId = getAutomationId(actionAccessible);
            control.where = QStringLiteral("QAction@") + menu->objectName() + QLatin1Char('/') + action->text();
            control.isShown = menu->isVisible() && action->isVisible();
            controls->push_back(control);
            if (QMenu* submenu = action->menu())
            {
                collectMenu(submenu, controls, depth + 1);
            }
        }
    }

    /// The assertions (a) - (c) of section 5.4 over the controls of one state; the failures are appended to \p failures.
    /// (a) every control has an object name; (b) the AutomationIds of the shown controls are pairwise different; (c) the
    /// object names of the controls - also of the hidden ones: QObject::findChild finds a hidden twin as well (a field of
    /// a collapsed section) - are unique, except the names of repeated rows, which carry an accessible
    /// identifier each and so differ by (b): the header check boxes of the card Tag, the segments of a path bar, the
    /// links and the badges of the expander cards (one per bar / card of a window - a part of a component, named by the
    /// component)
    static void checkControls(const std::vector<AccessibilityTestControl>& controls, const QString& state, QStringList* failures)
    {
        static const QStringList repeatedNames = { QStringLiteral("editContentTagHeader"), QStringLiteral("pathSegment"), QStringLiteral("expanderLink"), QStringLiteral("expanderBadge") };
        std::map<QString, int> automationIds;
        std::map<QString, int> names;
        std::set<const QObject*> counted;
        for (const AccessibilityTestControl& control : controls)
        {
            if (!counted.insert(control.object).second)
            {
                // A submenu is a child of its menu and a menu of its own: one control
                continue;
            }
            if (control.name.isEmpty())
            {
                failures->append(state + QStringLiteral(": no name: ") + control.where);
            }
            if (control.isShown)
            {
                ++automationIds[control.automationId];
            }
            if (!control.name.isEmpty() && !repeatedNames.contains(control.name))
            {
                ++names[control.name];
            }
        }
        for (const auto& [automationId, count] : automationIds)
        {
            if (count > 1)
            {
                failures->append(state + QStringLiteral(": AutomationId %1 times: ").arg(count) + automationId);
            }
        }
        for (const auto& [name, count] : names)
        {
            if (count > 1)
            {
                failures->append(state + QStringLiteral(": object name %1 times: ").arg(count) + name);
            }
        }
    }

    /// The sorted object names of the controls, each control once ((d) compares the multisets, pe6_a6_objectnames.md
    /// 5.4 (d): every walk of the row starts from the same history - the other selection, then the selection of the
    /// row -, so a name a rebuilt card gives twice shows as one more)
    static QStringList getNames(const std::vector<AccessibilityTestControl>& controls)
    {
        QStringList names;
        std::set<const QObject*> counted;
        for (const AccessibilityTestControl& control : controls)
        {
            if (counted.insert(control.object).second)
            {
                names << control.name;
            }
        }
        names.sort();
        return names;
    }

    /// The sorted AutomationIds of the controls, each control once ((d): an identifier or a path is built of object
    /// names, so a name of a part, which is no control - the section of a card -, shows here)
    static QStringList getAutomationIds(const std::vector<AccessibilityTestControl>& controls)
    {
        QStringList automationIds;
        std::set<const QObject*> counted;
        for (const AccessibilityTestControl& control : controls)
        {
            if (counted.insert(control.object).second)
            {
                automationIds << control.automationId;
            }
        }
        automationIds.sort();
        return automationIds;
    }

    /// The difference of two multisets of names: "-name" missing in \p actual, "+name" more in \p actual
    static QStringList getNameDifference(const QStringList& expected, const QStringList& actual)
    {
        std::map<QString, int> counts;
        for (const QString& name : expected)
        {
            --counts[name];
        }
        for (const QString& name : actual)
        {
            ++counts[name];
        }
        QStringList difference;
        for (const auto& [name, count] : counts)
        {
            if (count != 0)
            {
                difference << (count < 0 ? QStringLiteral("-") : QStringLiteral("+")) + name + QStringLiteral(" x%1").arg(std::abs(count));
            }
        }
        return difference;
    }

    /// Selects what the data row of everyIconButtonHasName / everyControlHasStableUniqueName names ("path", "text",
    /// "image", "form", "shading": the first object of the kind; "layer": the first layer; "tag": the paragraph P;
    /// "cell": the data cell TD of the table of createFullDocument(true); "nothing": nothing)
    static bool select(AccessibilityTestOpened& opened, const QString& selection)
    {
        Context* context = opened.context;
        // A layer or a tag is selected besides the objects: no object is selected with it
        opened.selection()->clear();
        settle();
        if (selection == QLatin1String("layer"))
        {
            pdf::PDFAppEditContentLayersService* layers = pdf::PDFAppEditContentLayersService::find(context);
            if (!layers || !waitFor([context]() { return context->getSession()->getLayers() && !context->getSession()->getLayers()->getLayers().empty(); }))
            {
                return false;
            }
            layers->setSelectedLayer(context->getSession()->getLayers()->getLayers().front().reference);
        }
        else if (selection == QLatin1String("tag") || selection == QLatin1String("cell"))
        {
            if (!waitFor([context]() { return context->getSession()->getStructure() != nullptr; }))
            {
                return false;
            }
            const QByteArray type = selection == QLatin1String("tag") ? QByteArrayLiteral("P") : QByteArrayLiteral("TD");
            std::vector<pdf::PDFContentStructureElementId> elements;
            for (const pdf::PDFContentStructureElement& element : context->getSession()->getStructure()->getElements())
            {
                if (element.type == type)
                {
                    elements.push_back(element.id);
                }
            }
            if (elements.size() != 1)
            {
                return false;
            }
            context->setStructureSelection(pdf::PDFAppEditContentStructureSelection::createElements(elements));
        }
        else if (selection == QLatin1String("nothing"))
        {
            opened.selection()->clear();
        }
        else
        {
            const NodeReference node = first(context, getKind(selection));
            if (!node.isValid())
            {
                return false;
            }
            opened.selection()->setNode(node);
        }
        settle();
        return true;
    }

    /// Every left tab shown once (its panel is built while it is shown), the tab of the data row last, then the
    /// selection of the row
    static bool showState(AccessibilityTestOpened& opened, const QString& selection)
    {
        const bool isElement = selection == QLatin1String("tag") || selection == QLatin1String("cell");
        const QString lastTab = selection == QLatin1String("layer") ? QStringLiteral("layers") : (isElement ? QStringLiteral("structure") : QStringLiteral("objects"));
        for (const QString& tab : { QStringLiteral("objects"), QStringLiteral("pages"), QStringLiteral("layers"), QStringLiteral("structure"), lastTab })
        {
            QAbstractButton* button = opened.gui ? opened.gui->getTabButton(tab) : nullptr;
            if (!button)
            {
                return false;
            }
            QTest::mouseClick(button, Qt::LeftButton);
            settle();
        }
        return select(opened, selection);
    }

    /// The controls of the window of the tool: the four parts (the toolbar of the tool with its View and Shape panels,
    /// the left panel, the card stack, the canvas with Find, the rulers, the notices and the bar of the group)
    static std::vector<AccessibilityTestControl> collectTool(const AccessibilityTestOpened& opened)
    {
        std::vector<AccessibilityTestControl> controls;
        const QWidget* canvas = opened.gui->getCanvas();
        for (QWidget* part : { opened.gui->getToolActionsWidget(), opened.gui->getLeftPanelWidget(), static_cast<QWidget*>(opened.gui->getCardStack()), static_cast<QWidget*>(opened.gui->getCanvas()) })
        {
            collectWidgets(part, canvas, &controls);
        }
        return controls;
    }

    /// Walks an open menu (checks (a) - (c) on it) and closes it
    static void checkMenu(QMenu* menu, const QString& state, QStringList* failures)
    {
        if (!menu)
        {
            failures->append(state + QStringLiteral(": the menu did not open"));
            return;
        }
        QPointer<QMenu> guard(menu);
        std::vector<AccessibilityTestControl> controls;
        collectMenu(menu, &controls);
        checkControls(controls, state, failures);
        if (guard)
        {
            guard->close();
        }
        settle();
    }

    /// Walks an open dialog (checks (a) - (c) on it) and rejects it
    static void checkDialog(QDialog* dialog, const QString& state, QStringList* failures)
    {
        if (!dialog)
        {
            failures->append(state + QStringLiteral(": the dialog did not open"));
            return;
        }
        QPointer<QDialog> guard(dialog);
        std::vector<AccessibilityTestControl> controls;
        collectWidgets(dialog, nullptr, &controls);
        checkControls(controls, state, failures);
        if (guard)
        {
            guard->reject();
        }
        settle();
    }
};

/// A card of a test registry with one icon button, which has only a tooltip (as a card of a later stage may have)
class AccessibilityTestCard : public pdf::PDFAppEditContentCard
{
public:
    explicit AccessibilityTestCard(pdf::PDFAppEditContentContext* context, QWidget* parent) :
        pdf::PDFAppEditContentCard(context, QStringLiteral("test-card"), parent)
    {
        QToolButton* button = new QToolButton(this);
        button->setObjectName(QStringLiteral("testCardButton"));
        button->setToolTip(QStringLiteral("Remove (Del)\nRemoves the row"));
    }

    virtual void updateCard() override { }
};

/// Its entry: always shown
class AccessibilityTestCardEntry : public pdf::PDFAppEditContentCardEntry
{
public:
    virtual QString getId() const override { return QStringLiteral("test-card"); }
    virtual bool isShown(const pdf::PDFAppEditContentContext* context) const override { return context != nullptr; }
    virtual bool isChangingModel() const override { return false; }
    virtual pdf::PDFAppEditContentCard* createCard(pdf::PDFAppEditContentContext* context, QWidget* parent) const override { return new AccessibilityTestCard(context, parent); }
};

class AppToolContentAccessibilityTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void init();
    void cleanup();

    // Item 6: the names of the icon buttons
    void buttonWithoutTooltipAndActionHasNoName();
    void buttonNameIsTooltipWithoutShortcut();
    void buttonNameFromAction();
    void everyIconButtonHasName_data();
    void everyIconButtonHasName();
    void cardButtonNamedWhenBuilt();
    void everyControlHasStableUniqueName_data();
    void everyControlHasStableUniqueName();
    void givenNameFollowsTooltip();
    void canvasNameFollowsLanguage();

    // Item 1: the trees
    void treeObjectsHasName();
    void treeRowOfEveryKindHasText();
    void treeRowTellsLockedAndHidden();

    // Item 2: F6
    void regionOrder();
    void regionOrderSkipsHiddenPanel();
    void regionFocusIsVisible();

    // Item 3: the canvas
    void canvasDescriptionTellsSelection();
    void selectionChangeAnnounced();
    void modeChangeAnnounced_data();
    void modeChangeAnnounced();
    void statusBarTellsModeAndSelection();
    void selectToolStatusTexts();

    // Item 4: the keyboard
    void keyboardSelectsMovesDeletes();
    void enterEditsSelectedObject();
    void enterStartsTextInTheMiddle();
    void everyCanvasActionReachableByKeyboard();

    // Item 5: the focus frame
    void focusRingAfterKeyboard();
    void focusRingNotAfterMouse();
    void focusRingMeasure();

    // Item 7: typing
    void cursorRectangleFollowsZoomAndScroll();
    void cursorRectangleOfRotatedText();
    void inputMethodOnlyWhileTyping();

    // Item 8: the cards and the panels
    void cardTabOrder_data();
    void cardTabOrder();
    void fieldsHaveLabels();
    void swatchTellsColor();
    void noticeAnnounced();
};

void AppToolContentAccessibilityTest::initTestCase()
{
    // The style of the application: it decides, when a focus ring is shown (the last input was a key)
    QApplication::setStyle(new pdf::PDFWidgetStyle());
}

void AppToolContentAccessibilityTest::init()
{
    qRegisterMetaType<pdf::PDFContentNodeReference>();
}

void AppToolContentAccessibilityTest::cleanup()
{
    pdf::PDFThemeManager::getInstance()->setScheme(pdf::PDFThemeColors::Scheme::Light);
}

// ------------------------------------------------------------------ item 6

void AppToolContentAccessibilityTest::buttonWithoutTooltipAndActionHasNoName()
{
    // Contract 9, item 6: a button with neither a tooltip nor an action gets no name (it is reported, nothing is
    // invented), and a walk over no widget names nothing
    QCOMPARE(pdf::PDFAppEditContentAccessibility::getButtonName(QString(), QString()), QString());
    QCOMPARE(pdf::PDFAppEditContentAccessibility::applyButtonNames(nullptr), QStringList());
}

void AppToolContentAccessibilityTest::buttonNameIsTooltipWithoutShortcut()
{
    // The tooltip of a tool button is "Title (Key)" and its description on the second line (PDFAppToolGUIContent::
    // createToolActions, the row note "toolbar": name · key · description): the name is the title
    QCOMPARE(Access::getButtonName(QStringLiteral("Rectangle (R)\nPick a shape, then drag on the page"), QStringLiteral("x")), QStringLiteral("Rectangle"));
    QCOMPARE(Access::getButtonName(QStringLiteral("Find (Ctrl+F)"), QString()), QStringLiteral("Find"));
    QCOMPARE(Access::getButtonName(QStringLiteral("Multiple\nKeeps the creation tool active to place several objects."), QString()), QStringLiteral("Multiple"));

    // Parentheses, which are no key, stay (a title may end by them)
    QCOMPARE(Access::getButtonName(QStringLiteral("Fill (none)"), QString()), QStringLiteral("Fill (none)"));
    QCOMPARE(Access::getButtonName(QStringLiteral("Close"), QStringLiteral("Other")), QStringLiteral("Close"));
}

void AppToolContentAccessibilityTest::buttonNameFromAction()
{
    // Without a tooltip the text of the action without the marks of a menu: & of a mnemonic, the ellipsis; && is &
    QCOMPARE(Access::getButtonName(QString(), QStringLiteral("&Bring to Front…")), QStringLiteral("Bring to Front"));
    QCOMPARE(Access::getButtonName(QString(), QStringLiteral("Fill && Stroke")), QStringLiteral("Fill & Stroke"));
    QCOMPARE(Access::getButtonName(QString(), QStringLiteral("Delete Layer...")), QStringLiteral("Delete Layer"));

    // The walk: a textless button gets the name of its tooltip or of its default action; a button with a text, with a
    // name or with neither stays as it is, the last one is reported by its object name
    QWidget root;
    QToolButton* byTooltip = new QToolButton(&root);
    byTooltip->setToolTip(QStringLiteral("Close (Esc)"));
    QToolButton* byAction = new QToolButton(&root);
    QAction* action = new QAction(QStringLiteral("&Rename…"), &root);
    byAction->setDefaultAction(action);
    byAction->setText(QString());
    byAction->setToolTip(QString());
    QToolButton* withText = new QToolButton(&root);
    withText->setText(QStringLiteral("Apply"));
    withText->setToolTip(QStringLiteral("Other (A)"));
    QToolButton* named = new QToolButton(&root);
    named->setAccessibleName(QStringLiteral("Own"));
    named->setToolTip(QStringLiteral("Other"));
    QToolButton* nothing = new QToolButton(&root);
    nothing->setObjectName(QStringLiteral("nothing"));
    QCOMPARE(Access::applyButtonNames(&root), QStringList({ QStringLiteral("nothing") }));
    QCOMPARE(byTooltip->accessibleName(), QStringLiteral("Close"));
    QCOMPARE(byAction->accessibleName(), QStringLiteral("Rename"));
    QVERIFY(withText->accessibleName().isEmpty());
    QCOMPARE(named->accessibleName(), QStringLiteral("Own"));
}

void AppToolContentAccessibilityTest::everyIconButtonHasName_data()
{
    QTest::addColumn<QString>("selection");
    for (const char* selection : { "path", "text", "image", "form", "shading", "layer", "tag", "nothing" })
    {
        QTest::newRow(selection) << QString::fromLatin1(selection);
    }
}

void AppToolContentAccessibilityTest::everyIconButtonHasName()
{
    // Item 6: with the cards of the selection of the row shown and every left tab shown once, no textless button of
    // the tool lacks an accessible name - applyButtonNames reports none and each has a name
    using H = AccessibilityTestHelper;
    QFETCH(QString, selection);
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibilityTestOpened opened = H::open(fixture, H::createFullDocument(), QStringLiteral("names.pdf"));
    QVERIFY(opened.isValid());
    Context* context = opened.context;

    // Nothing is reported unnamed: the clear button of the filter of Objects is named by the text of its action, the
    // segments of the alignment of the card Text by their tooltips (the buttons of the frame)
    QStringList unnamed;

    // Every left tab once (its panel and its rows are built and checked while it is shown), the row's tab last
    const QString lastTab = selection == QLatin1String("layer") ? QStringLiteral("layers") : (selection == QLatin1String("tag") ? QStringLiteral("structure") : QStringLiteral("objects"));
    for (const QString& tab : { QStringLiteral("objects"), QStringLiteral("pages"), QStringLiteral("layers"), QStringLiteral("structure"), lastTab })
    {
        QAbstractButton* button = opened.gui->getTabButton(tab);
        QVERIFY2(button, qPrintable(tab));
        QTest::mouseClick(button, Qt::LeftButton);
        H::settle();
        unnamed << H::getUnnamedButtons(opened.gui->getLeftPanelWidget());
        unnamed << Access::applyButtonNames(opened.gui->getLeftPanelWidget());
    }

    if (selection == QLatin1String("layer"))
    {
        pdf::PDFAppEditContentLayersService* layers = pdf::PDFAppEditContentLayersService::find(context);
        QVERIFY(layers);
        QVERIFY(H::waitFor([context]() { return context->getSession()->getLayers() && !context->getSession()->getLayers()->getLayers().empty(); }));
        layers->setSelectedLayer(context->getSession()->getLayers()->getLayers().front().reference);
    }
    else if (selection == QLatin1String("tag"))
    {
        QVERIFY(H::waitFor([context]() { return context->getSession()->getStructure() != nullptr; }));
        std::vector<pdf::PDFContentStructureElementId> elements;
        for (const pdf::PDFContentStructureElement& element : context->getSession()->getStructure()->getElements())
        {
            if (element.type == "P")
            {
                elements.push_back(element.id);
            }
        }
        QCOMPARE(elements.size(), size_t(1));
        context->setStructureSelection(pdf::PDFAppEditContentStructureSelection::createElements(elements));
    }
    else if (selection != QLatin1String("nothing"))
    {
        const NodeReference node = H::first(context, H::getKind(selection));
        QVERIFY(node.isValid());
        opened.selection()->setNode(node);
    }
    H::settle();
    QVERIFY(!opened.gui->getCardStack()->getCardIds().isEmpty());

    // The names, which the tool gave (the walk of the parts, when they were built), then a walk of the row reports none
    for (QWidget* part : { opened.gui->getToolActionsWidget(), opened.gui->getLeftPanelWidget(), static_cast<QWidget*>(opened.gui->getCardStack()), static_cast<QWidget*>(opened.gui->getCanvas()) })
    {
        QVERIFY(part);
        unnamed << H::getUnnamedButtons(part);
        unnamed << Access::applyButtonNames(part);
    }
    unnamed.removeDuplicates();
    QVERIFY2(unnamed.isEmpty(), qPrintable(unnamed.join(QStringLiteral(", "))));

    // The clear button of the filter of Objects (made by Qt, shown only with a text in the field, so the walk above
    // does not meet it): named by the text of its action
    QLineEdit* filter = opened.gui->getLeftPanelWidget()->findChild<QLineEdit*>(QStringLiteral("editContentObjectsFilter"));
    QVERIFY(filter);
    // (the button of the action QLineEdit::setClearButtonEnabled adds; the search field has a leading search icon too)
    QToolButton* clear = nullptr;
    for (QToolButton* button : filter->findChildren<QToolButton*>())
    {
        clear = button->defaultAction() && button->defaultAction()->objectName() == QLatin1String("_q_qlineeditclearaction") ? button : clear;
    }
    QVERIFY(clear);
    QCOMPARE(QAccessible::queryAccessibleInterface(clear)->text(QAccessible::Name), QStringLiteral("Clear filter"));
    H::close(opened);
}

void AppToolContentAccessibilityTest::cardButtonNamedWhenBuilt()
{
    // A card built later (the stack builds the cards of a selection from the event loop) gets the names of its icon
    // buttons when the stack has built it: the tooltip without its key and without the description line
    using H = AccessibilityTestHelper;
    pdf::PDFAppEditContentRegistry registry;
    QVERIFY(registry.addCard(std::make_unique<AccessibilityTestCardEntry>()));
    QPointer<Context> context = new Context(pdf::PDFDocumentPointer(new pdf::PDFDocument(H::createDocument())), pdf::PDFCMSPointer(), &registry, nullptr);
    QPointer<pdf::PDFAppEditContentCardStack> stack = new pdf::PDFAppEditContentCardStack(context, nullptr);
    stack->resize(320, 600);
    stack->show();
    QTRY_VERIFY(stack->getCard(QStringLiteral("test-card")));
    QToolButton* button = stack->findChild<QToolButton*>(QStringLiteral("testCardButton"));
    QVERIFY(button);
    QCOMPARE(button->accessibleName(), QStringLiteral("Remove"));

    pdf::PDFDeferredDeletion::retire(stack.data());
    pdf::PDFDeferredDeletion::retire(context.data());
    pdf::PDFDeferredDeletion::flush();
}

void AppToolContentAccessibilityTest::everyControlHasStableUniqueName_data()
{
    everyIconButtonHasName_data();

    // R36-3: a cell of a table - the card Tag repeats its header rows (editContentTagHeader, one per header cell), whose
    // identifiers tell them apart (pe6_a6_objectnames.md, D2)
    QTest::newRow("cell") << QStringLiteral("cell");
}

void AppToolContentAccessibilityTest::everyControlHasStableUniqueName()
{
    // pe6_a6_objectnames.md section 5: every control of the tool - of the toolbar, the left panel, the card stack, the
    // canvas, of the menus and the dialogs the tool opens - has an object name (a), the controls shown at once have
    // pairwise different AutomationIds (b) and object names (c, except the repeated header rows of the card Tag, which
    // carry an identifier each), and the names do not depend on the selection nor on the language (d). Not walked: the
    // dialog of the errors of Apply (it needs a failed write; its buttons are named in openApplyErrors) and Go to Page
    // (it needs a second page; its field and buttons are named in openGoToPage).
    using H = AccessibilityTestHelper;
    QFETCH(QString, selection);
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibilityTestOpened opened = H::open(fixture, H::createFullDocument(selection == QLatin1String("cell")), QStringLiteral("objectnames.pdf"));
    QVERIFY(opened.isValid());
    Context* context = opened.context;
    QStringList failures;

    // Find and the rulers shown (widgets of the canvas)
    context->getOptions()->setValue(QLatin1String(pdf::PDFAppEditContentOptions::SHOW_RULERS), true);
    pdf::PDFAppEditContentFindController* find = pdf::PDFAppEditContentFind::getController(context);
    QVERIFY(find);
    context->triggerAction(QString::fromLatin1(pdf::PDFAppEditContentActionIds::FIND));
    QVERIFY(H::waitFor([find]() { return find->isPanelVisible(); }));

    // The other selection of (d) once before the first walk: the walks after it start from the same history
    const QString otherSelection = selection == QLatin1String("text") ? QStringLiteral("path") : QStringLiteral("text");
    QVERIFY(H::select(opened, otherSelection));
    QVERIFY(H::showState(opened, selection));
    QVERIFY(!opened.gui->getCardStack()->getCardIds().isEmpty());
    const std::vector<AccessibilityTestControl> controls = H::collectTool(opened);
    QVERIFY(controls.size() > 50);
    H::checkControls(controls, QStringLiteral("tool"), &failures);
    if (selection == QLatin1String("cell"))
    {
        // The walk meets the repeated header rows: two header cells, two shown check boxes of one name
        int headerRows = 0;
        for (const AccessibilityTestControl& control : controls)
        {
            headerRows += (control.name == QLatin1String("editContentTagHeader") && control.isShown) ? 1 : 0;
        }
        QCOMPARE(headerRows, 2);
    }

    // The menus, each opened by its public opener and walked while it is open; the dialogs
    const QPoint point = opened.view()->mapToGlobal(opened.view()->rect().center());
    pdf::PDFAppEditContentMenus* menus = opened.gui->getMenus();
    QVERIFY(menus);
    H::checkMenu(menus->openMenu(QString::fromLatin1(pdf::PDFAppEditContentMenuIds::CONTEXT), point), QStringLiteral("menu context"), &failures);
    if (selection == QLatin1String("layer"))
    {
        H::checkMenu(menus->openMenu(QString::fromLatin1(pdf::PDFAppEditContentMenuIds::LAYER_ROW), point), QStringLiteral("menu layer-row"), &failures);
        pdf::PDFAppEditContentLayersService* layers = pdf::PDFAppEditContentLayersService::find(context);
        QVERIFY(layers);
        layers->requestDelete(context->getSession()->getLayers()->getLayers().front().reference);
        QVERIFY(H::waitFor([layers]() { return layers->getDeleteDialog() != nullptr; }));
        H::settle();
        H::checkDialog(layers->getDeleteDialog(), QStringLiteral("dialog Delete Layer"), &failures);
    }
    if (selection == QLatin1String("tag"))
    {
        H::checkMenu(menus->openMenu(QString::fromLatin1(pdf::PDFAppEditContentMenuIds::TAG_ROW), point), QStringLiteral("menu tag-row"), &failures);
        pdf::PDFAppEditContentStructureTabService* structure = pdf::PDFAppEditContentStructureTabService::find(context);
        QVERIFY(structure);
        structure->showMoreTypesMenu(point);
        H::checkMenu(structure->getMoreTypesMenu(), QStringLiteral("menu More types of Structure"), &failures);
    }
    if (selection == QLatin1String("path"))
    {
        // The card Tag of a path: Tag as and More types; the pattern menu of Fill (the last row of the space combo box,
        // "Pattern…"); Clear Page
        pdf::PDFAppEditContentTagService* tags = pdf::PDFAppEditContentTagService::find(context);
        QVERIFY(tags);
        H::checkMenu(tags->openTagAsMenu(point), QStringLiteral("menu Tag as"), &failures);
        H::checkMenu(tags->openMoreTypesMenu(point), QStringLiteral("menu More types"), &failures);

        pdf::PDFComboBox* space = opened.gui->getCardStack()->findChild<pdf::PDFComboBox*>(QStringLiteral("editContentFillSpace"));
        QVERIFY(space);
        QCOMPARE(space->itemText(space->count() - 1), QStringLiteral("Pattern…"));
        space->setCurrentIndex(space->count() - 1);
        Q_EMIT space->activated(space->count() - 1);
        QMenu* patternMenu = nullptr;
        QVERIFY(H::waitFor([&patternMenu, &fixture]()
        {
            patternMenu = fixture.window->findChild<QMenu*>(QStringLiteral("editContentFillPatternMenu"));
            return patternMenu && patternMenu->isVisible();
        }));
        H::checkMenu(patternMenu, QStringLiteral("menu Pattern of Fill"), &failures);

        H::checkDialog(opened.gui->openClearPageQuestion(), QStringLiteral("dialog Clear Page"), &failures);
    }
    if (selection == QLatin1String("form"))
    {
        // The bar of the group: the form entered
        context->requestIsolation(H::first(context, pdf::PDFContentNodeKind::FormUse));
        QVERIFY(H::waitFor([context]() { return !context->getIsolationPath().empty(); }));
        H::settle();
        H::checkControls(H::collectTool(opened), QStringLiteral("form entered"), &failures);
        context->requestLeaveIsolation(1);
        QVERIFY(H::waitFor([context]() { return context->getIsolationPath().empty(); }));
        H::settle();
    }
    QVERIFY2(failures.isEmpty(), qPrintable(failures.join(QLatin1Char('\n'))));

    // (d) the same names: after another selection and back (the card stack is built again), and in another language
    // (every text of the tool changes; the parts are built again)
    const QStringList names = H::getNames(controls);
    const QStringList automationIds = H::getAutomationIds(controls);
    QVERIFY(H::select(opened, otherSelection));
    QVERIFY(H::showState(opened, selection));
    const std::vector<AccessibilityTestControl> reselectedControls = H::collectTool(opened);
    const QStringList reselected = H::getNameDifference(names, H::getNames(reselectedControls)) + H::getNameDifference(automationIds, H::getAutomationIds(reselectedControls));
    QVERIFY2(reselected.isEmpty(), qPrintable(QStringLiteral("selected again: ") + reselected.join(QStringLiteral(", "))));
    H::checkControls(reselectedControls, QStringLiteral("selected again"), &failures);
    QVERIFY2(failures.isEmpty(), qPrintable(failures.join(QLatin1Char('\n'))));

    AccessibilityTestTranslator translator;
    QVERIFY(QCoreApplication::installTranslator(&translator));
    const auto removeTranslator = qScopeGuard([&translator]() { QCoreApplication::removeTranslator(&translator); });
    H::settle();
    QVERIFY(H::select(opened, otherSelection));     // the parts are new: the same history again
    QVERIFY(H::showState(opened, selection));
    QVERIFY(opened.gui->getToolActionsWidget());
    bool isTranslated = false;
    for (const QAbstractButton* button : opened.gui->getToolActionsWidget()->findChildren<QAbstractButton*>())
    {
        isTranslated = isTranslated || button->toolTip().startsWith(QLatin1String("T:")) || button->text().startsWith(QLatin1String("T:"));
    }
    QVERIFY(isTranslated);
    const std::vector<AccessibilityTestControl> translated = H::collectTool(opened);
    const QStringList retranslated = H::getNameDifference(names, H::getNames(translated)) + H::getNameDifference(automationIds, H::getAutomationIds(translated));
    QVERIFY2(retranslated.isEmpty(), qPrintable(QStringLiteral("another language: ") + retranslated.join(QStringLiteral(", "))));
    H::checkControls(translated, QStringLiteral("translated"), &failures);
    QVERIFY2(failures.isEmpty(), qPrintable(failures.join(QLatin1Char('\n'))));

    QCoreApplication::removeTranslator(&translator);
    H::settle();
    H::close(opened);
}

void AppToolContentAccessibilityTest::givenNameFollowsTooltip()
{
    // R34-10: a name the walk gave is made again by the next walk from the tooltip as it is now (a tooltip, which
    // changed with the state or the language); a name the code gave itself stays; a tooltip gone takes the given name
    // away (the button is reported)
    QWidget root;
    QToolButton* byTooltip = new QToolButton(&root);
    byTooltip->setObjectName(QStringLiteral("byTooltip"));
    byTooltip->setToolTip(QStringLiteral("Close (Esc)"));
    QToolButton* own = new QToolButton(&root);
    own->setAccessibleName(QStringLiteral("Own"));
    own->setToolTip(QStringLiteral("Other"));
    QCOMPARE(Access::applyButtonNames(&root), QStringList());
    QCOMPARE(byTooltip->accessibleName(), QStringLiteral("Close"));

    byTooltip->setToolTip(QStringLiteral("Open (O)\nOpens the row"));
    own->setToolTip(QStringLiteral("Changed"));
    QCOMPARE(Access::applyButtonNames(&root), QStringList());
    QCOMPARE(byTooltip->accessibleName(), QStringLiteral("Open"));
    QCOMPARE(own->accessibleName(), QStringLiteral("Own"));

    root.show();
    byTooltip->setToolTip(QString());
    QCOMPARE(Access::applyButtonNames(&root), QStringList({ QStringLiteral("byTooltip") }));
    QVERIFY(byTooltip->accessibleName().isEmpty());
}

void AppToolContentAccessibilityTest::canvasNameFollowsLanguage()
{
    // R34-10: the canvas is not built again by a change of the language (the parts of the tool are); its accessible name
    // and description are made in the new language, and back
    using H = AccessibilityTestHelper;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibilityTestOpened opened = H::open(fixture, H::createDocument(), QStringLiteral("language.pdf"));
    QVERIFY(opened.isValid());
    QPointer<pdf::PDFAppEditContentView> view = opened.view();
    QCOMPARE(view->accessibleName(), QStringLiteral("Page canvas"));
    QVERIFY(view->accessibleDescription().startsWith(QLatin1String("No object selected.")));

    AccessibilityTestTranslator translator;
    QVERIFY(QCoreApplication::installTranslator(&translator));
    const auto removeTranslator = qScopeGuard([&translator]() { QCoreApplication::removeTranslator(&translator); });
    H::settle();
    QVERIFY(view);
    QCOMPARE(opened.view(), view.data());
    QCOMPARE(view->accessibleName(), QStringLiteral("T:Page canvas"));
    QVERIFY2(view->accessibleDescription().startsWith(QLatin1String("T:No object selected.")), qPrintable(view->accessibleDescription()));

    QCoreApplication::removeTranslator(&translator);
    H::settle();
    QCOMPARE(view->accessibleName(), QStringLiteral("Page canvas"));
    QVERIFY(view->accessibleDescription().startsWith(QLatin1String("No object selected.")));
    H::close(opened);
}

// ------------------------------------------------------------------ item 1

void AppToolContentAccessibilityTest::treeObjectsHasName()
{
    // The trees of the tabs are named by the titles of their tabs (the frames: side-tab-objects, -layers, -structure)
    using H = AccessibilityTestHelper;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibilityTestOpened opened = H::open(fixture, H::createFullDocument(), QStringLiteral("trees.pdf"));
    QVERIFY(opened.isValid());

    QWidget* left = opened.gui->getLeftPanelWidget();
    pdf::PDFAppEditContentObjectsPanel* objects = left->findChild<pdf::PDFAppEditContentObjectsPanel*>();
    pdf::PDFAppEditContentLayersTab* layers = left->findChild<pdf::PDFAppEditContentLayersTab*>();
    QVERIFY(objects && layers);
    QCOMPARE(objects->getTree()->accessibleName(), QStringLiteral("Objects"));
    QCOMPARE(layers->getTree()->accessibleName(), QStringLiteral("Layers"));

    QStringList names;
    for (const QTreeView* tree : left->findChildren<QTreeView*>())
    {
        names << tree->accessibleName();
    }
    names.sort();
    QCOMPARE(names, QStringList({ QStringLiteral("Layers"), QStringLiteral("Objects"), QStringLiteral("Structure") }));
    H::close(opened);
}

void AppToolContentAccessibilityTest::treeRowOfEveryKindHasText()
{
    // A row without a text of the document (a path, an image, a form) says its kind, as the tree shows it
    using H = AccessibilityTestHelper;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibilityTestOpened opened = H::open(fixture, H::createFullDocument(), QStringLiteral("rows.pdf"));
    QVERIFY(opened.isValid());

    pdf::PDFAppEditContentObjectsPanel* panel = opened.gui->getLeftPanelWidget()->findChild<pdf::PDFAppEditContentObjectsPanel*>();
    QVERIFY(panel);
    pdf::PDFAppEditContentObjectsModel* model = qobject_cast<pdf::PDFAppEditContentObjectsModel*>(panel->getTree()->model());
    QVERIFY(model);
    for (const pdf::PDFContentNodeKind kind : { pdf::PDFContentNodeKind::Path, pdf::PDFContentNodeKind::TextObject, pdf::PDFContentNodeKind::Image, pdf::PDFContentNodeKind::FormUse })
    {
        const NodeReference node = H::first(opened.context, kind);
        QVERIFY(node.isValid());
        const QModelIndex index = model->getIndex(node);
        QVERIFY(index.isValid());
        const QString kindText = index.data(pdf::PDFAppEditContentObjectsModel::KindTextRole).toString();
        const QString text = index.data(Qt::AccessibleTextRole).toString();
        QVERIFY2(!kindText.isEmpty() && text.startsWith(kindText), qPrintable(text));
        QCOMPARE(text, index.data(Qt::DisplayRole).toString());
    }

    // The image of the page: "Image" first (the kind of the row of the tree)
    QVERIFY(model->getIndex(H::first(opened.context, pdf::PDFContentNodeKind::Image)).data(Qt::AccessibleTextRole).toString().startsWith(QStringLiteral("Image")));
    H::close(opened);
}

void AppToolContentAccessibilityTest::treeRowTellsLockedAndHidden()
{
    // The states of a row as text, not only as an icon: locked, hidden, both (the separator of the details of a row)
    using H = AccessibilityTestHelper;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibilityTestOpened opened = H::open(fixture, H::createDocument(), QStringLiteral("states.pdf"));
    QVERIFY(opened.isValid());

    pdf::PDFAppEditContentObjectsPanel* panel = opened.gui->getLeftPanelWidget()->findChild<pdf::PDFAppEditContentObjectsPanel*>();
    pdf::PDFAppEditContentObjectsModel* model = panel ? qobject_cast<pdf::PDFAppEditContentObjectsModel*>(panel->getTree()->model()) : nullptr;
    QVERIFY(model);
    const NodeReference rectangle = H::first(opened.context, pdf::PDFContentNodeKind::Path);
    pdf::PDFContentEditSession* session = opened.context->getSession();
    QVERIFY(!model->getIndex(rectangle).data(Qt::AccessibleDescriptionRole).toString().contains(QStringLiteral("Locked")));

    session->setNodeLocked(rectangle, true);
    H::settle();
    QCOMPARE(model->getIndex(rectangle).data(Qt::AccessibleDescriptionRole).toString(), QStringLiteral("Locked"));

    session->setNodeLocked(rectangle, false);
    session->setNodeHidden(rectangle, true);
    H::settle();
    QCOMPARE(model->getIndex(rectangle).data(Qt::AccessibleDescriptionRole).toString(), QStringLiteral("Hidden"));

    session->setNodeLocked(rectangle, true);
    H::settle();
    QCOMPARE(model->getIndex(rectangle).data(Qt::AccessibleDescriptionRole).toString(), QStringLiteral("Locked") + pdf::PDFComponentPainter::getDetailSeparator() + QStringLiteral("Hidden"));
    H::close(opened);
}

// ------------------------------------------------------------------ item 2

void AppToolContentAccessibilityTest::regionOrder()
{
    // F6: the toolbar -> the left panel -> the canvas -> the right panel -> the toolbar; Shift+F6 the other way
    using H = AccessibilityTestHelper;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibilityTestOpened opened = H::open(fixture, H::createDocument(), QStringLiteral("regions.pdf"));
    QVERIFY(opened.isValid());
    opened.selection()->setNode(H::first(opened.context, pdf::PDFContentNodeKind::Path));
    H::settle();

    const std::vector<QWidget*> regions = opened.gui->getKeyboard()->getRegions();
    QCOMPARE(regions.size(), size_t(4));
    QAbstractButton* select = opened.gui->getToolButton(QString::fromLatin1(pdf::PDFAppEditContentToolIds::SELECT));
    QVERIFY(select);
    select->setFocus(Qt::OtherFocusReason);
    QTRY_COMPARE(H::getFocusRegion(regions), 0);

    for (const int expected : { 1, 2, 3, 0 })
    {
        H::pressF6(false);
        QCOMPARE(H::getFocusRegion(regions), expected);
    }
    for (const int expected : { 3, 2, 1, 0 })
    {
        H::pressF6(true);
        QCOMPARE(H::getFocusRegion(regions), expected);
    }
    H::close(opened);
}

void AppToolContentAccessibilityTest::regionOrderSkipsHiddenPanel()
{
    // A hidden region is skipped: with the right panel hidden F6 goes the canvas -> the toolbar (three regions)
    using H = AccessibilityTestHelper;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibilityTestOpened opened = H::open(fixture, H::createDocument(), QStringLiteral("hidden.pdf"));
    QVERIFY(opened.isValid());
    const std::vector<QWidget*> regions = opened.gui->getKeyboard()->getRegions();
    QCOMPARE(regions.size(), size_t(4));
    QVERIFY(opened.shell->getRightPanel());
    opened.shell->getRightPanel()->hide();
    H::settle();
    QVERIFY(!regions[3]->isVisible());

    opened.view()->setFocus(Qt::OtherFocusReason);
    QTRY_COMPARE(H::getFocusRegion(regions), 2);
    for (const int expected : { 0, 1, 2 })
    {
        H::pressF6(false);
        QCOMPARE(H::getFocusRegion(regions), expected);
    }
    H::pressF6(true);
    QCOMPARE(H::getFocusRegion(regions), 1);
    H::close(opened);
}

void AppToolContentAccessibilityTest::regionFocusIsVisible()
{
    // After each F6 the focus widget is shown, enabled and takes the focus by Tab; on the canvas the item of the
    // selection asks for its ring (whether the style shows it after a shortcut is the style's: reported)
    using H = AccessibilityTestHelper;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibilityTestOpened opened = H::open(fixture, H::createDocument(), QStringLiteral("visible.pdf"));
    QVERIFY(opened.isValid());
    const std::vector<QWidget*> regions = opened.gui->getKeyboard()->getRegions();
    opened.gui->getToolButton(QString::fromLatin1(pdf::PDFAppEditContentToolIds::SELECT))->setFocus(Qt::OtherFocusReason);
    QTRY_COMPARE(H::getFocusRegion(regions), 0);
    for (int i = 0; i < 4; ++i)
    {
        H::pressF6(false);
        const QWidget* focus = QApplication::focusWidget();
        QVERIFY(focus);
        QVERIFY2(focus->isVisible() && focus->isEnabled() && (focus->focusPolicy() & Qt::TabFocus) == Qt::TabFocus, qPrintable(focus->objectName()));
        if (focus == opened.view())
        {
            QVERIFY(opened.view()->hasFocus());
        }
    }
    H::close(opened);
}

// ------------------------------------------------------------------ item 3

void AppToolContentAccessibilityTest::canvasDescriptionTellsSelection()
{
    // The description of the canvas: the selection and the tool (the tool by the name of its button), the edited group
    // first
    using H = AccessibilityTestHelper;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibilityTestOpened opened = H::open(fixture, H::createFullDocument(), QStringLiteral("description.pdf"));
    QVERIFY(opened.isValid());
    pdf::PDFAppEditContentView* view = opened.view();
    QCOMPARE(view->accessibleDescription(), QStringLiteral("No object selected. Select tool."));

    const NodeReference rectangle = H::first(opened.context, pdf::PDFContentNodeKind::Path);
    opened.selection()->setNode(rectangle);
    H::settle();
    QCOMPARE(view->accessibleDescription(), QStringLiteral("Path selected. Select tool."));

    opened.selection()->setNodes({ rectangle, H::first(opened.context, pdf::PDFContentNodeKind::Image) });
    H::settle();
    QCOMPARE(view->accessibleDescription(), QStringLiteral("2 objects selected. Select tool."));

    // Inside of the form: the name of the segment of the bar of the group
    opened.selection()->clear();
    opened.context->requestIsolation(H::first(opened.context, pdf::PDFContentNodeKind::FormUse));
    QVERIFY(H::waitFor([&opened]() { return !opened.context->getIsolationPath().empty(); }));
    H::settle();
    const QString title = opened.context->getIsolationPath().back().title;
    QVERIFY(!title.isEmpty());
    QCOMPARE(view->accessibleDescription(), QStringLiteral("Editing %1. No object selected. Select tool.").arg(title));
    H::close(opened);
}

void AppToolContentAccessibilityTest::selectionChangeAnnounced()
{
    // One announcement per change of the selection, with the description; more changes in one turn are one
    using H = AccessibilityTestHelper;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibilityTestOpened opened = H::open(fixture, H::createDocument(), QStringLiteral("announce.pdf"));
    QVERIFY(opened.isValid());
    pdf::PDFAppEditContentView* view = opened.view();
    const int count = view->getAnnouncementCount();

    const NodeReference rectangle = H::first(opened.context, pdf::PDFContentNodeKind::Path);
    opened.selection()->setNode(rectangle);
    H::settle();
    QCOMPARE(view->getAnnouncementCount(), count + 1);
    QCOMPARE(view->getAnnouncementText(), QStringLiteral("Path selected. Select tool."));

    opened.selection()->setNode(H::first(opened.context, pdf::PDFContentNodeKind::Image));
    opened.selection()->addNode(rectangle);
    H::settle();
    QCOMPARE(view->getAnnouncementCount(), count + 2);
    QCOMPARE(view->getAnnouncementText(), QStringLiteral("2 objects selected. Select tool."));
    H::close(opened);
}

void AppToolContentAccessibilityTest::modeChangeAnnounced_data()
{
    QTest::addColumn<QString>("mode");
    for (const QString& mode : AccessibilityTestHelper::getModes())
    {
        QTest::newRow(qPrintable(mode)) << mode;
    }
}

void AppToolContentAccessibilityTest::modeChangeAnnounced()
{
    // A change of the mode is one announcement with the text the status bar shows for it; the start of typing tells
    // the caret (R10-8: "Typing in the text · " and the character at the caret)
    using H = AccessibilityTestHelper;
    QFETCH(QString, mode);
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibilityTestOpened opened = H::open(fixture, H::createFullDocument(), QStringLiteral("mode.pdf"));
    QVERIFY(opened.isValid());
    QVERIFY(H::prepareMode(opened, mode));
    H::settle();
    pdf::PDFAppEditContentView* view = opened.view();
    const int count = view->getAnnouncementCount();

    QVERIFY(H::changeMode(opened, mode));
    H::settle();
    QCOMPARE(view->getAnnouncementCount(), count + 1);
    const QString status = opened.gui->getStatusText();
    QVERIFY(!status.isEmpty());
    if (mode == QLatin1String("typingStarted"))
    {
        QVERIFY2(view->getAnnouncementText().startsWith(QStringLiteral("Typing in the text · ")), qPrintable(view->getAnnouncementText()));
        QVERIFY(status.startsWith(QStringLiteral("Typing in the text")));
    }
    else if (mode == QLatin1String("typingEnded"))
    {
        // The text stays selected: the status of the frame edit-content-v2
        QCOMPARE(view->getAnnouncementText(), QStringLiteral("Text block selected · drag to move · double-click to type in it · Ctrl+drag copies"));
        QCOMPARE(view->getAnnouncementText(), status);
    }
    else if (mode == QLatin1String("previewOff"))
    {
        // Nothing selected: the status of the frame -nothing-selected
        QCOMPARE(view->getAnnouncementText(), QStringLiteral("Click an object to select it · double-click a text to type in it · Ctrl+A selects everything on the page"));
        QCOMPARE(view->getAnnouncementText(), status);
    }
    else
    {
        QCOMPARE(view->getAnnouncementText(), status);
    }
    H::close(opened);
}

void AppToolContentAccessibilityTest::statusBarTellsModeAndSelection()
{
    // Every change of the mode has its text in the status bar, which is the announced text. The exception: the start of
    // typing announces the character at the caret (R10-8), the status bar the keys of typing. (The end of typing leaves
    // a text selected and the end of Preview nothing selected: the status texts of the frames edit-content-v2 and
    // -nothing-selected, selectToolStatusTexts.)
    using H = AccessibilityTestHelper;
    const QStringList exceptions = { QStringLiteral("typingStarted") };
    QStringList differences;
    for (const QString& mode : H::getModes())
    {
        pdftest::AppToolShellFixture fixture;
        QVERIFY(fixture.window);
        AccessibilityTestOpened opened = H::open(fixture, H::createFullDocument(), QStringLiteral("status-%1.pdf").arg(mode));
        QVERIFY(opened.isValid());
        QVERIFY(H::prepareMode(opened, mode));
        H::settle();
        QVERIFY(H::changeMode(opened, mode));
        H::settle();
        const QString status = opened.gui->getStatusText();
        QVERIFY2(!status.isEmpty(), qPrintable(mode));
        if (status != opened.view()->getAnnouncementText())
        {
            differences << mode;
        }
        H::close(opened);
    }
    QCOMPARE(differences, exceptions);
}

void AppToolContentAccessibilityTest::selectToolStatusTexts()
{
    // The two status texts of the tool Select, which the frames draw (P62c's report): nothing selected (the frame
    // -nothing-selected), one text selected (the frame edit-content-v2); the grid and the rulers are off (their frame
    // -grid-rulers has its own text)
    using H = AccessibilityTestHelper;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibilityTestOpened opened = H::open(fixture, H::createDocument(), QStringLiteral("selectstatus.pdf"));
    QVERIFY(opened.isValid());
    opened.controller()->activateSelectTool();
    opened.selection()->clear();
    H::settle();
    QCOMPARE(opened.gui->getStatusText(), QStringLiteral("Click an object to select it · double-click a text to type in it · Ctrl+A selects everything on the page"));

    opened.selection()->setNode(H::first(opened.context, pdf::PDFContentNodeKind::TextObject));
    H::settle();
    QCOMPARE(opened.gui->getStatusText(), QStringLiteral("Text block selected · drag to move · double-click to type in it · Ctrl+drag copies"));
    H::close(opened);
}

// ------------------------------------------------------------------ item 4

void AppToolContentAccessibilityTest::keyboardSelectsMovesDeletes()
{
    // Tab selects the first object, an arrow moves it by 1 pt (the key table: "Arrows" "Move by 1 pt"), Delete
    // removes it, Ctrl+Z brings it back
    using H = AccessibilityTestHelper;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibilityTestOpened opened = H::open(fixture, H::createDocument(), QStringLiteral("keys.pdf"));
    QVERIFY(opened.isValid());
    pdf::PDFAppEditContentView* view = opened.view();
    view->setFocus(Qt::OtherFocusReason);
    QTRY_VERIFY(view->hasFocus());

    const NodeReference rectangle = H::first(opened.context, pdf::PDFContentNodeKind::Path);
    QTest::keyClick(view, Qt::Key_Tab);
    H::settle();
    QCOMPARE(opened.selection()->getKeyNode(), rectangle);

    const QRectF before = pdf::PDFAppEditContentGeometryHelper::getPageBoundingBox(opened.context, rectangle);
    QTest::keyClick(view, Qt::Key_Right);
    H::settle();
    const QRectF after = pdf::PDFAppEditContentGeometryHelper::getPageBoundingBox(opened.context, rectangle);
    QVERIFY2(qAbs(after.left() - before.left() - 1.0) < 1e-6 && qAbs(after.top() - before.top()) < 1e-6, qPrintable(QStringLiteral("%1 -> %2").arg(before.left()).arg(after.left())));

    QTest::keyClick(view, Qt::Key_Delete);
    H::settle();
    QTRY_COMPARE(H::nodes(opened.context, pdf::PDFContentNodeKind::Path).size(), size_t(0));

    QTest::keyClick(view, Qt::Key_Z, Qt::ControlModifier);
    H::settle();
    QTRY_COMPARE(H::nodes(opened.context, pdf::PDFContentNodeKind::Path).size(), size_t(1));
    H::close(opened);
}

void AppToolContentAccessibilityTest::enterEditsSelectedObject()
{
    // Decisions 17 - 19: Enter on the selected text types in it - with the tool Select and with the tool Text (a new
    // text only with nothing selected); a selected path with the tool Text: the editor of its nodes, as Enter of Select
    using H = AccessibilityTestHelper;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibilityTestOpened opened = H::open(fixture, H::createDocument(), QStringLiteral("enter.pdf"));
    QVERIFY(opened.isValid());
    pdf::PDFAppEditContentView* view = opened.view();
    pdf::PDFAppEditContentTextEditor* editor = pdf::PDFAppEditContentTextEditor::get(opened.context);
    QVERIFY(editor);
    const NodeReference text = H::first(opened.context, pdf::PDFContentNodeKind::TextObject);
    const NodeReference rectangle = H::first(opened.context, pdf::PDFContentNodeKind::Path);
    view->setFocus(Qt::OtherFocusReason);

    // The tool Select
    opened.selection()->setNode(text);
    QTest::keyClick(view, Qt::Key_Return);
    H::settle();
    QVERIFY(editor->isTyping());
    QCOMPARE(editor->getTextNode(), text);
    QTest::keyClick(view, Qt::Key_Escape);
    H::settle();
    QVERIFY(!editor->isTyping());

    // The tool Text with the text selected
    QVERIFY(opened.controller()->activateTool(QString::fromLatin1(pdf::PDFAppEditContentToolIds::TEXT)));
    opened.selection()->setNode(text);
    H::settle();
    QTest::keyClick(view, Qt::Key_Enter, Qt::KeypadModifier);
    H::settle();
    QVERIFY(!editor->isNewTextPending());
    QVERIFY(editor->isTyping());
    QCOMPARE(editor->getTextNode(), text);
    QTest::keyClick(view, Qt::Key_Escape);
    H::settle();

    // The tool Text with the path selected: no new text, the editor of the nodes of the path
    QVERIFY(opened.controller()->activateTool(QString::fromLatin1(pdf::PDFAppEditContentToolIds::TEXT)));
    opened.selection()->setNode(rectangle);
    H::settle();
    QTest::keyClick(view, Qt::Key_Return);
    H::settle();
    QVERIFY(!editor->isNewTextPending() && !editor->isTyping());
    QCOMPARE(opened.controller()->getActiveToolId(), QString::fromLatin1(pdf::PDFAppEditContentToolIds::NODES));
    H::close(opened);
}

void AppToolContentAccessibilityTest::enterStartsTextInTheMiddle()
{
    // The tool Text, nothing selected: Enter (and Enter of the keypad) begins a line in the middle of the visible part
    // of the page - after a scroll, which moves the visible middle away from the middle of the page
    using H = AccessibilityTestHelper;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibilityTestOpened opened = H::open(fixture, H::createDocument(), QStringLiteral("middle.pdf"));
    QVERIFY(opened.isValid());
    pdf::PDFAppEditContentView* view = opened.view();
    pdf::PDFAppEditContentTextEditor* editor = pdf::PDFAppEditContentTextEditor::get(opened.context);
    view->setZoom(2.0);
    view->centerOn(QPointF(150.0, 60.0));
    H::settle();
    const QPointF middle = view->getVisibleCenter();
    QVERIFY(QLineF(middle, QPointF(100.0, 100.0)).length() > 20.0);

    for (const int key : { int(Qt::Key_Return), int(Qt::Key_Enter) })
    {
        QVERIFY(opened.controller()->activateTool(QString::fromLatin1(pdf::PDFAppEditContentToolIds::TEXT)));
        opened.selection()->clear();
        view->setFocus(Qt::OtherFocusReason);
        H::settle();
        QTest::keyClick(view, Qt::Key(key), key == Qt::Key_Enter ? Qt::KeypadModifier : Qt::NoModifier);
        H::settle();
        QVERIFY(editor->isNewTextPending());
        const QPointF pixel = view->viewportTransform().map(editor->getNewTextOrigin());
        const QPointF expected = view->viewportTransform().map(middle);
        QVERIFY2(qAbs(pixel.x() - expected.x()) <= 1.0 && qAbs(pixel.y() - expected.y()) <= 1.0, qPrintable(QStringLiteral("%1 %2 / %3 %4").arg(pixel.x()).arg(pixel.y()).arg(expected.x()).arg(expected.y())));
        QTest::keyClick(view, Qt::Key_Escape);
        H::settle();
    }
    H::close(opened);
}

void AppToolContentAccessibilityTest::everyCanvasActionReachableByKeyboard()
{
    // Every action of the registry has a key, answers a command of the application (its shortcut, the menu of the
    // window) or has a row in a menu, which opens by the keyboard (the context menu of the canvas and of the trees by
    // the menu key, View and the toolbar by Tab); Shift+F10 / the menu key on the canvas opens the menu at the selection
    using H = AccessibilityTestHelper;
    using Ids = pdf::PDFAppEditContentMenuIds;
    const QStringList menus = { QString::fromLatin1(Ids::CONTEXT), QString::fromLatin1(Ids::VIEW), QString::fromLatin1(Ids::TOOLBAR), QString::fromLatin1(Ids::LAYER_ROW),
                                QString::fromLatin1(Ids::TAG_ROW) };

    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibilityTestOpened opened = H::open(fixture, H::createDocument(), QStringLiteral("reach.pdf"));
    QVERIFY(opened.isValid());

    // Reached by a button of a card, of a panel or of the bar of the group (Tab in the right panel, F6) and reported as
    // such (no key, no menu row): the card Clipping, the card Image, the operations with paths of the card Arrange,
    // the button New Layer of the tab Layers, the bar of the group (Enter on a group enters it), the card of a pattern,
    // the card of a shared form, the cards of the tags and of the artifacts
    const QStringList cardButtons = { QStringLiteral("release-clipping"), QStringLiteral("edit-clipping-path"), QStringLiteral("image.replace"), QStringLiteral("image.crop"),
                                      QStringLiteral("image.save"), QStringLiteral("path.unite"), QStringLiteral("path.subtract"), QStringLiteral("path.intersect"),
                                      QStringLiteral("path.exclude"), QStringLiteral("layer.new"), QStringLiteral("enter-group"), QStringLiteral("leave-group"),
                                      QStringLiteral("edit-pattern-cell"), QStringLiteral("form.make-unique"), QStringLiteral("mark-artifact"), QStringLiteral("untag"),
                                      QStringLiteral("artifact.select-on-page") };
    QStringList unreachable;
    for (const pdf::PDFAppEditContentActionEntry* action : opened.context->getRegistry()->getActions())
    {
        bool isReachable = !action->getKeys().empty() || !action->getApplicationCommandIds().isEmpty();
        for (const pdf::PDFAppEditContentActionEntry::Placement& placement : action->getPlacements())
        {
            isReachable = isReachable || menus.contains(placement.menuId);
        }
        if (!isReachable)
        {
            unreachable << action->getId();
        }
    }
    QCOMPARE(unreachable, cardButtons);

    // The context menu by the keyboard: the platform sends the event with the reason Keyboard to the focus widget
    pdf::PDFAppEditContentView* view = opened.view();
    H::setPixelPerPoint(view);
    opened.selection()->setNode(H::first(opened.context, pdf::PDFContentNodeKind::Path));
    H::settle();
    view->setFocus(Qt::OtherFocusReason);
    QSignalSpy menu(opened.context.data(), &Context::contextMenuRequested);
    QContextMenuEvent event(QContextMenuEvent::Keyboard, QPoint(), QPoint());
    QApplication::sendEvent(view, &event);
    QCOMPARE(menu.count(), 1);
    QCOMPARE(menu.front().at(0).toString(), QString::fromLatin1(Ids::CONTEXT));
    const QPoint expected = view->viewport()->mapToGlobal(view->mapFromScene(QRectF(10.0, 10.0, 50.0, 50.0)).boundingRect().center());
    const QPoint position = menu.front().at(1).toPoint();
    QVERIFY2((position - expected).manhattanLength() <= 2, qPrintable(QStringLiteral("%1 %2 / %3 %4").arg(position.x()).arg(position.y()).arg(expected.x()).arg(expected.y())));
    H::settle();
    if (QWidget* popup = QApplication::activePopupWidget())
    {
        popup->close();
    }
    H::settle();
    H::close(opened);
}

// ------------------------------------------------------------------ item 5

void AppToolContentAccessibilityTest::focusRingAfterKeyboard()
{
    // A key on the canvas (Tab selects the first object) shows the ring around the selection
    using H = AccessibilityTestHelper;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibilityTestOpened opened = H::open(fixture, H::createDocument(), QStringLiteral("ring.pdf"));
    QVERIFY(opened.isValid());
    pdf::PDFAppEditContentView* view = opened.view();
    view->setFocus(Qt::OtherFocusReason);
    QTRY_VERIFY(view->hasFocus());
    QTest::keyClick(view, Qt::Key_Tab);
    H::settle();
    QVERIFY(!opened.selection()->isEmpty());
    QVERIFY(pdf::PDFWidgetStyle::isFocusRingVisible(view));
    QVERIFY(!view->getContentScene()->getSelectionItem()->getFocusBox().isNull());
    H::close(opened);
}

void AppToolContentAccessibilityTest::focusRingNotAfterMouse()
{
    // A click (also on the object, which is selected already) hides the ring
    using H = AccessibilityTestHelper;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibilityTestOpened opened = H::open(fixture, H::createDocument(), QStringLiteral("mouse.pdf"));
    QVERIFY(opened.isValid());
    pdf::PDFAppEditContentView* view = opened.view();
    H::setPixelPerPoint(view);
    view->setFocus(Qt::OtherFocusReason);
    QTRY_VERIFY(view->hasFocus());
    QTest::keyClick(view, Qt::Key_Tab);
    H::settle();
    QVERIFY(!view->getContentScene()->getSelectionItem()->getFocusBox().isNull());

    QTest::mouseClick(view->viewport(), Qt::LeftButton, Qt::NoModifier, view->mapFromScene(QPointF(35.0, 35.0)));
    H::settle();
    QCOMPARE(opened.selection()->getKeyNode(), H::first(opened.context, pdf::PDFContentNodeKind::Path));
    QVERIFY(view->hasFocus());
    QVERIFY(view->getContentScene()->getSelectionItem()->getFocusBox().isNull());
    H::close(opened);
}

void AppToolContentAccessibilityTest::focusRingMeasure()
{
    // The frame -keyboard: the ring is 2 px of border/focus, its outer edge 1 px outside of the rectangle of the
    // selection (the frame of the object 3 px outside of the object: FRAME_OFFSET); at one pixel per point the left edge
    // of the red rectangle (x = 10) is a pixel edge, the ring covers the two pixel columns 10 - 3 - 1 and 10 - 3 exactly
    using H = AccessibilityTestHelper;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibilityTestOpened opened = H::open(fixture, H::createDocument(), QStringLiteral("measure.pdf"));
    QVERIFY(opened.isValid());
    pdf::PDFAppEditContentView* view = opened.view();
    H::setPixelPerPoint(view);
    view->setFocus(Qt::OtherFocusReason);
    QTRY_VERIFY(view->hasFocus());
    QTest::keyClick(view, Qt::Key_Tab);
    H::settle();
    QCOMPARE(opened.selection()->getKeyNode(), H::first(opened.context, pdf::PDFContentNodeKind::Path));

    const QImage image = pdftest::AppToolShellFixture::render(view, 1.0).convertToFormat(QImage::Format_RGB32);
    const QRgb focus = pdf::PDFThemeManager::getInstance()->getColor(pdf::PDFThemeColors::BorderFocus).rgb() & 0xFFFFFF;
    const QPointF topLeft = view->viewportTransform().map(QPointF(10.0, 60.0));
    QCOMPARE(topLeft.x(), qRound(topLeft.x()));

    // A line across the left edge at a quarter of the height (away from the handles at the corners and the middle)
    const int edge = qRound(topLeft.x()) - int(pdf::PDFAppEditContentSelectionItem::FRAME_OFFSET);
    const int y = qRound(topLeft.y()) + 12;
    QString row;
    for (int x = edge - 4; x <= edge + 3; ++x)
    {
        row += (image.pixel(x, y) & 0xFFFFFF) == focus ? QLatin1Char('#') : QLatin1Char('.');
    }
    QCOMPARE(row, QStringLiteral("...##..."));

    // The same at the top edge (its pixel row 60 - 3 - 1 and 60 - 3 on the screen, y goes down)
    const int top = qRound(topLeft.y()) - int(pdf::PDFAppEditContentSelectionItem::FRAME_OFFSET);
    const int x = qRound(topLeft.x()) + 12;
    QString column;
    for (int line = top - 4; line <= top + 3; ++line)
    {
        column += (image.pixel(x, line) & 0xFFFFFF) == focus ? QLatin1Char('#') : QLatin1Char('.');
    }
    QCOMPARE(column, QStringLiteral("...##..."));

    // No pixel of the leak color
    QCOMPARE(pdftest::AppToolShellFixture::countLeakPixels(pdftest::AppToolShellFixture::render(fixture.window, 1.0)), 0);
    H::close(opened);
}

// ------------------------------------------------------------------ item 7

void AppToolContentAccessibilityTest::cursorRectangleFollowsZoomAndScroll()
{
    // The rectangle of the caret for an input method and a magnifier: in the coordinates of the view, the caret of the
    // page mapped by the zoom and the scroll of now; a move of the caret tells QInputMethod
    using H = AccessibilityTestHelper;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibilityTestOpened opened = H::open(fixture, H::createDocument(), QStringLiteral("caret.pdf"));
    QVERIFY(opened.isValid());
    pdf::PDFAppEditContentView* view = opened.view();
    pdf::PDFAppEditContentTextEditor* editor = pdf::PDFAppEditContentTextEditor::get(opened.context);
    const NodeReference text = H::first(opened.context, pdf::PDFContentNodeKind::TextObject);
    opened.selection()->setNode(text);
    view->setFocus(Qt::OtherFocusReason);
    QVERIFY(opened.controller()->activateEditorTool(text));
    H::settle();
    QVERIFY(editor->isTyping());
    editor->setCaret(2, false);
    H::settle();

    QSignalSpy moved(QGuiApplication::inputMethod(), &QInputMethod::cursorRectangleChanged);
    editor->setCaret(1, false);
    H::settle();
    QVERIFY(moved.count() >= 1);
    editor->setCaret(2, false);
    H::settle();

    for (const qreal zoom : { 72.0 / view->logicalDpiX(), 144.0 / view->logicalDpiX() })
    {
        for (const QPointF& center : { QPointF(100.0, 100.0), QPointF(60.0, 140.0) })
        {
            view->setZoom(zoom);
            view->centerOn(center);
            H::settle();
            const QLineF caret = editor->getCaretLine();
            const QRectF expected = view->viewportTransform().mapRect(QRectF(caret.p1(), caret.p2()).normalized());
            const QRectF rectangle = view->inputMethodQuery(Qt::ImCursorRectangle).toRectF();
            QVERIFY2(!rectangle.isNull(), "no rectangle");
            QVERIFY2(qAbs(rectangle.center().x() - expected.center().x()) <= 1.0 && qAbs(rectangle.top() - expected.top()) <= 1.0 && qAbs(rectangle.bottom() - expected.bottom()) <= 1.0,
                     qPrintable(QStringLiteral("%1 %2 %3 %4 / %5 %6 %7 %8").arg(rectangle.x()).arg(rectangle.y()).arg(rectangle.width()).arg(rectangle.height())
                                .arg(expected.x()).arg(expected.y()).arg(expected.width()).arg(expected.height())));
        }
    }
    H::close(opened);
}

void AppToolContentAccessibilityTest::cursorRectangleOfRotatedText()
{
    // A text turned by 90 degrees: the caret lies across the page; its rectangle is the bounding box of the turned caret
    // (wider than tall)
    using H = AccessibilityTestHelper;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibilityTestOpened opened = H::open(fixture, H::createDocument(true), QStringLiteral("rotated.pdf"));
    QVERIFY(opened.isValid());
    pdf::PDFAppEditContentView* view = opened.view();
    pdf::PDFAppEditContentTextEditor* editor = pdf::PDFAppEditContentTextEditor::get(opened.context);
    const NodeReference text = H::first(opened.context, pdf::PDFContentNodeKind::TextObject);
    opened.selection()->setNode(text);
    view->setFocus(Qt::OtherFocusReason);
    QVERIFY(opened.controller()->activateEditorTool(text));
    H::settle();
    QVERIFY(editor->isTyping());
    editor->setCaret(1, false);
    H::setPixelPerPoint(view);

    const QRectF rectangle = view->inputMethodQuery(Qt::ImCursorRectangle).toRectF();
    const QLineF caret = editor->getCaretLine();
    const QRectF expected = view->viewportTransform().mapRect(QRectF(caret.p1(), caret.p2()).normalized());
    QVERIFY2(rectangle.width() > rectangle.height() * 2.0, qPrintable(QStringLiteral("%1 x %2").arg(rectangle.width()).arg(rectangle.height())));
    QVERIFY(qAbs(rectangle.left() - expected.left()) <= 1.0 && qAbs(rectangle.right() - expected.right()) <= 1.0 && qAbs(rectangle.center().y() - expected.center().y()) <= 1.0);
    H::close(opened);
}

void AppToolContentAccessibilityTest::inputMethodOnlyWhileTyping()
{
    // The view takes the input method only while typing: not before, yes while, not after Esc
    using H = AccessibilityTestHelper;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibilityTestOpened opened = H::open(fixture, H::createDocument(), QStringLiteral("enabled.pdf"));
    QVERIFY(opened.isValid());
    pdf::PDFAppEditContentView* view = opened.view();
    const NodeReference text = H::first(opened.context, pdf::PDFContentNodeKind::TextObject);
    view->setFocus(Qt::OtherFocusReason);
    QVERIFY(!view->inputMethodQuery(Qt::ImEnabled).toBool());

    opened.selection()->setNode(text);
    QVERIFY(opened.controller()->activateEditorTool(text));
    H::settle();
    QVERIFY(view->inputMethodQuery(Qt::ImEnabled).toBool());

    QTest::keyClick(view, Qt::Key_Escape);
    H::settle();
    QVERIFY(!pdf::PDFAppEditContentTextEditor::get(opened.context)->isTyping());
    QVERIFY(!view->inputMethodQuery(Qt::ImEnabled).toBool());
    H::close(opened);
}

// ------------------------------------------------------------------ item 8

void AppToolContentAccessibilityTest::cardTabOrder_data()
{
    QTest::addColumn<QString>("selection");
    for (const char* selection : { "path", "text", "image", "form", "shading", "nothing" })
    {
        QTest::newRow(selection) << QString::fromLatin1(selection);
    }
}

void AppToolContentAccessibilityTest::cardTabOrder()
{
    // Tab through each card shown for the selection of the row visits its fields in the order of the screen: row by row
    // from the top, left to right (the rule of contract 9, item 8)
    using H = AccessibilityTestHelper;
    QFETCH(QString, selection);
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibilityTestOpened opened = H::open(fixture, H::createFullDocument(), QStringLiteral("order.pdf"));
    QVERIFY(opened.isValid());
    if (selection != QLatin1String("nothing"))
    {
        const NodeReference node = H::first(opened.context, H::getKind(selection));
        QVERIFY(node.isValid());
        opened.selection()->setNode(node);
    }
    H::settle();

    pdf::PDFAppEditContentCardStack* stack = opened.gui->getCardStack();
    QStringList failures;
    size_t walked = 0;
    for (const QString& cardId : stack->getCardIds())
    {
        QWidget* card = stack->getCard(cardId);
        QVERIFY(card);
        std::vector<QWidget*> focusable;
        for (QWidget* widget : card->findChildren<QWidget*>())
        {
            if (widget->isVisible() && widget->isEnabled() && (widget->focusPolicy() & Qt::TabFocus) == Qt::TabFocus && !widget->focusProxy())
            {
                focusable.push_back(widget);
            }
        }
        if (focusable.empty())
        {
            continue;
        }
        std::stable_sort(focusable.begin(), focusable.end(), [card](const QWidget* a, const QWidget* b) { return H::isBefore(card, a, b); });
        const std::vector<QWidget*> visited = H::walkCard(card, focusable.front());
        walked += visited.size();
        for (size_t i = 1; i < visited.size(); ++i)
        {
            if (!H::isBefore(card, visited[i - 1], visited[i]))
            {
                failures << QStringLiteral("%1: %2 before %3").arg(cardId, visited[i - 1]->objectName(), visited[i]->objectName());
            }
        }
    }
    QVERIFY2(failures.isEmpty(), qPrintable(failures.join(QStringLiteral("; "))));
    QVERIFY2(selection == QLatin1String("nothing") || walked >= 2, qPrintable(QString::number(walked)));
    H::close(opened);
}

void AppToolContentAccessibilityTest::fieldsHaveLabels()
{
    // Every editable field of the cards of a path, a text, an image and a form is named: its accessible name, or a label
    // whose buddy it is
    using H = AccessibilityTestHelper;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibilityTestOpened opened = H::open(fixture, H::createFullDocument(), QStringLiteral("labels.pdf"));
    QVERIFY(opened.isValid());
    QStringList unnamed;
    size_t fieldCount = 0;
    for (const pdf::PDFContentNodeKind kind : { pdf::PDFContentNodeKind::Path, pdf::PDFContentNodeKind::TextObject, pdf::PDFContentNodeKind::Image, pdf::PDFContentNodeKind::FormUse,
                                                pdf::PDFContentNodeKind::Shading })
    {
        opened.selection()->setNode(H::first(opened.context, kind));
        H::settle();
        QWidget* stack = opened.gui->getCardStack();
        const QList<QLabel*> labels = stack->findChildren<QLabel*>();
        for (QWidget* field : H::getFields(stack))
        {
            ++fieldCount;
            const bool hasBuddy = std::any_of(labels.cbegin(), labels.cend(), [field](const QLabel* label) { return label->buddy() == field && !label->text().isEmpty(); });
            if (field->accessibleName().isEmpty() && !hasBuddy)
            {
                unnamed << field->objectName();
            }
        }
    }
    unnamed.removeDuplicates();
    QVERIFY2(unnamed.isEmpty(), qPrintable(unnamed.join(QStringLiteral(", "))));
    QVERIFY2(fieldCount >= 4, qPrintable(QString::number(fieldCount)));
    H::close(opened);
}

void AppToolContentAccessibilityTest::swatchTellsColor()
{
    // The swatch of the fill of the red rectangle tells its color as text by its name (the owner, 2026-12-04: a swatch of
    // the page says its space and value, as its tooltip) and its row by its description (Fill)
    using H = AccessibilityTestHelper;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibilityTestOpened opened = H::open(fixture, H::createDocument(), QStringLiteral("swatch.pdf"));
    QVERIFY(opened.isValid());
    opened.selection()->setNode(H::first(opened.context, pdf::PDFContentNodeKind::Path));
    H::settle();
    for (const QString& row : { QStringLiteral("Fill"), QStringLiteral("Stroke") })
    {
        QAbstractButton* swatch = opened.gui->getCardStack()->findChild<QAbstractButton*>(QStringLiteral("editContent%1Swatch0").arg(row));
        QVERIFY(swatch && swatch->isVisible());
        const QAccessibleInterface* accessible = QAccessible::queryAccessibleInterface(swatch);
        QVERIFY(accessible);
        QCOMPARE(accessible->text(QAccessible::Name), QStringLiteral("DeviceRGB #ff0000"));
        QCOMPARE(swatch->toolTip(), QStringLiteral("DeviceRGB #ff0000"));
        QCOMPARE(swatch->accessibleDescription(), row);
        QCOMPARE(accessible->text(QAccessible::Description), row);
    }
    H::close(opened);
}

void AppToolContentAccessibilityTest::noticeAnnounced()
{
    // A notice, which appears, is announced with its title and its text: the page, which cannot be read (a state of the
    // page, as the complex page and the scanned page are); the notice of Preview is the announced mode instead
    using H = AccessibilityTestHelper;
    using D = pdftest::ContentTestDocuments;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibilityTestOpened opened = H::open(fixture, D::createBrokenContentsDocument(QByteArrayLiteral("10 10 50 50 re f"), QByteArrayLiteral("100 100 20 20 re f"), D::createNoResources),
                                             QStringLiteral("broken.pdf"));
    QVERIFY(opened.isValid());
    H::settle();
    pdf::PDFAppEditContentView* view = opened.view();
    const std::optional<pdf::PDFAppEditContentNoticeRequest> notice = opened.gui->getNotices()->getCurrent();
    QVERIFY(notice);
    QCOMPARE(notice->id, QString::fromLatin1(pdf::PDFAppEditContentNoticeIds::READ_ONLY_PAGE));
    QCOMPARE(view->getAnnouncementText(), notice->title + QLatin1Char('\n') + notice->text);
    QWidget* noticeWidget = opened.gui->getCanvas()->getNoticeWidget();
    QVERIFY(noticeWidget);
    QCOMPARE(noticeWidget->accessibleName(), notice->title);
    QCOMPARE(noticeWidget->accessibleDescription(), notice->text);

    // An event notice of the tool: one announcement
    const int count = view->getAnnouncementCount();
    pdf::PDFAppEditContentNoticeRequest request;
    request.id = QStringLiteral("test-event");
    request.kind = pdf::PDFAppEditContentNoticeRequest::Kind::Event;
    request.title = QStringLiteral("Title");
    request.text = QStringLiteral("Text of the notice");
    opened.context->showNotice(request);
    H::settle();
    QCOMPARE(view->getAnnouncementCount(), count + 1);
    QCOMPARE(view->getAnnouncementText(), QStringLiteral("Title\nText of the notice"));
    H::close(opened);
}

QTEST_MAIN(AppToolContentAccessibilityTest)

#include "tst_apptoolcontentaccessibilitytest.moc"
