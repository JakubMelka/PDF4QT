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

#include "editorplugin.h"
#include "pdfdrawwidget.h"
#include "pdfutils.h"
#include "pdfpagecontenteditorwidget.h"
#include "pdfpagecontenteditorstylesettings.h"
#include "pdfdocumentbuilder.h"
#include "pdfcertificatemanagerdialog.h"
#include "pdfdocumentwriter.h"
#include "pdfpagecontenteditorprocessor.h"
#include "pdfpagecontenteditorcontentstreambuilder.h"
#include "pdfstreamfilters.h"
#include "pdfoptimizer.h"

#include <QAction>
#include <QToolButton>
#include <QMainWindow>
#include <QMessageBox>
#include <QFileDialog>
#include <QSettings>
#include <QCoreApplication>
#include <QKeyEvent>
#include <QFocusEvent>
#include <QLineEdit>
#include <QStatusBar>

namespace pdfplugin
{

/// Line editor placed over a line of text on the page. Enter (or a click
/// elsewhere) accepts the edited text, Escape discards it.
class EditorPluginInlineTextEdit : public QLineEdit
{
public:
    explicit EditorPluginInlineTextEdit(QWidget* parent, std::function<void(bool)> finished) :
        QLineEdit(parent),
        m_finished(std::move(finished))
    {

    }

protected:
    virtual void keyPressEvent(QKeyEvent* event) override
    {
        switch (event->key())
        {
            case Qt::Key_Escape:
                event->accept();
                m_finished(false);
                return;

            case Qt::Key_Return:
            case Qt::Key_Enter:
                event->accept();
                m_finished(true);
                return;

            default:
                break;
        }

        QLineEdit::keyPressEvent(event);
    }

    virtual void focusOutEvent(QFocusEvent* event) override
    {
        QLineEdit::focusOutEvent(event);

        // The context menu of the line editor does not finish the editing
        if (event->reason() != Qt::PopupFocusReason)
        {
            m_finished(true);
        }
    }

private:
    std::function<void(bool)> m_finished;
};

EditorPlugin::EditorPlugin() :
    pdf::PDFPlugin(nullptr),
    m_actions({ }),
    m_tools({ }),
    m_editorWidget(nullptr),
    m_scene(nullptr),
    m_sceneSelectionChangeEnabled(true),
    m_isSaving(false),
    m_isUndoRedoInProgress(false)
{
    m_scene.setIsPageContentDrawSuppressed(true);
}

void EditorPlugin::setWidget(pdf::PDFWidget* widget)
{
    Q_ASSERT(!m_widget);

    BaseClass::setWidget(widget);

    QAction* activateAction = new QAction(QIcon(":/pdfplugins/editorplugin/activate.svg"), tr("&Edit page content"), this);
    QAction* createTextAction = new QAction(QIcon(":/pdfplugins/editorplugin/create-text.svg"), tr("Create &Text Label"), this);
    QAction* createFreehandCurveAction = new QAction(QIcon(":/pdfplugins/editorplugin/create-freehand-curve.svg"), tr("Create &Freehand Curve"), this);
    QAction* createAcceptMarkAction = new QAction(QIcon(":/pdfplugins/editorplugin/create-yes-mark.svg"), tr("Create &Accept Mark"), this);
    QAction* createRejectMarkAction = new QAction(QIcon(":/pdfplugins/editorplugin/create-no-mark.svg"), tr("Create &Reject Mark"), this);
    QAction* createRectangleAction = new QAction(QIcon(":/pdfplugins/editorplugin/create-rectangle.svg"), tr("Create R&ectangle"), this);
    QAction* createRoundedRectangleAction = new QAction(QIcon(":/pdfplugins/editorplugin/create-rounded-rectangle.svg"), tr("&Create Rounded Rectangle"), this);
    QAction* createHorizontalLineAction = new QAction(QIcon(":/pdfplugins/editorplugin/create-horizontal-line.svg"), tr("Create &Horizontal Line"), this);
    QAction* createVerticalLineAction = new QAction(QIcon(":/pdfplugins/editorplugin/create-vertical-line.svg"), tr("Create &Vertical Line"), this);
    QAction* createLineAction = new QAction(QIcon(":/pdfplugins/editorplugin/create-line.svg"), tr("Create L&ine"), this);
    QAction* createDotAction = new QAction(QIcon(":/pdfplugins/editorplugin/create-dot.svg"), tr("Create &Dot"), this);
    QAction* createSvgImageAction = new QAction(QIcon(":/pdfplugins/editorplugin/create-svg-image.svg"), tr("Create &SVG Image"), this);
    QAction* createMultipleElementsAction = new QAction(QIcon(":/pdfplugins/editorplugin/create-multiple.svg"), tr("Create &Multiple Elements"), this);
    QAction* undoAction = new QAction(QIcon(":/resources/undo.svg"), tr("&Undo"), this);
    QAction* redoAction = new QAction(QIcon(":/resources/redo.svg"), tr("&Redo"), this);
    QAction* clearAction = new QAction(QIcon(":/pdfplugins/editorplugin/clear.svg"), tr("Clear A&ll Graphics"), this);

    activateAction->setObjectName("editortool_activateAction");
    createTextAction->setObjectName("editortool_createTextAction");
    createFreehandCurveAction->setObjectName("editortool_createFreehandCurveAction");
    createAcceptMarkAction->setObjectName("editortool_createAcceptMarkAction");
    createRejectMarkAction->setObjectName("editortool_createRejectMarkAction");
    createRectangleAction->setObjectName("editortool_createRectangleAction");
    createRoundedRectangleAction->setObjectName("editortool_createRoundedRectangleAction");
    createHorizontalLineAction->setObjectName("editortool_createHorizontalLineAction");
    createVerticalLineAction->setObjectName("editortool_createVerticalLineAction");
    createLineAction->setObjectName("editortool_createLineAction");
    createDotAction->setObjectName("editortool_createDotAction");
    createSvgImageAction->setObjectName("editortool_createSvgImageAction");
    createMultipleElementsAction->setObjectName("editortool_createMultipleElementsAction");
    undoAction->setObjectName("editortool_undoAction");
    redoAction->setObjectName("editortool_redoAction");
    clearAction->setObjectName("editortool_clearAction");

    activateAction->setCheckable(true);
    createTextAction->setCheckable(true);
    createFreehandCurveAction->setCheckable(true);
    createAcceptMarkAction->setCheckable(true);
    createRejectMarkAction->setCheckable(true);
    createRectangleAction->setCheckable(true);
    createRoundedRectangleAction->setCheckable(true);
    createHorizontalLineAction->setCheckable(true);
    createVerticalLineAction->setCheckable(true);
    createLineAction->setCheckable(true);
    createDotAction->setCheckable(true);
    createSvgImageAction->setCheckable(true);
    createMultipleElementsAction->setCheckable(true);
    createMultipleElementsAction->setToolTip(tr("Create Multiple Elements\n\n"
                                                "The creation tool stays active after an element has been created "
                                                "and the size of the last created element is reused, so a single click "
                                                "creates the next element of the same size. "
                                                "Hold Shift to define a different size."));

    m_actions[Activate] = activateAction;
    m_actions[Text] = createTextAction;
    m_actions[FreehandCurve] = createFreehandCurveAction;
    m_actions[AcceptMark] = createAcceptMarkAction;
    m_actions[RejectMark] = createRejectMarkAction;
    m_actions[Rectangle] = createRectangleAction;
    m_actions[RoundedRectangle] = createRoundedRectangleAction;
    m_actions[HorizontalLine] = createHorizontalLineAction;
    m_actions[VerticalLine] = createVerticalLineAction;
    m_actions[Line] = createLineAction;
    m_actions[Dot] = createDotAction;
    m_actions[SvgImage] = createSvgImageAction;
    m_actions[CreateMultipleElements] = createMultipleElementsAction;
    m_actions[Undo] = undoAction;
    m_actions[Redo] = redoAction;
    m_actions[Clear] = clearAction;

    undoAction->setShortcut(QKeySequence::Undo);
    redoAction->setShortcut(QKeySequence::Redo);

    // Jakub Melka: the tool actions are enabled only when the page content editing
    // is active, so single letter shortcuts do not collide with the rest of the
    // application. While a text label is being edited, the printable characters are
    // consumed by the text editor, so the shortcuts do not interfere with typing.
    activateAction->setShortcut(QKeySequence("Ctrl+Shift+E"));
    createTextAction->setShortcut(QKeySequence("T"));
    createFreehandCurveAction->setShortcut(QKeySequence("F"));
    createAcceptMarkAction->setShortcut(QKeySequence("A"));
    createRejectMarkAction->setShortcut(QKeySequence("X"));
    createRectangleAction->setShortcut(QKeySequence("R"));
    createRoundedRectangleAction->setShortcut(QKeySequence("Shift+R"));
    createHorizontalLineAction->setShortcut(QKeySequence("H"));
    createVerticalLineAction->setShortcut(QKeySequence("V"));
    createLineAction->setShortcut(QKeySequence("L"));
    createDotAction->setShortcut(QKeySequence("D"));
    createSvgImageAction->setShortcut(QKeySequence("I"));
    createMultipleElementsAction->setShortcut(QKeySequence("M"));

    QFile acceptMarkFile(":/pdfplugins/editorplugin/accept-mark.svg");
    QByteArray acceptMarkContent;
    if (acceptMarkFile.open(QFile::ReadOnly))
    {
        acceptMarkContent = acceptMarkFile.readAll();
        acceptMarkFile.close();
    }

    QFile rejectMarkFile(":/pdfplugins/editorplugin/reject-mark.svg");
    QByteArray rejectMarkContent;
    if (rejectMarkFile.open(QFile::ReadOnly))
    {
        rejectMarkContent = rejectMarkFile.readAll();
        rejectMarkFile.close();
    }

    m_tools[TextTool] = new pdf::PDFCreatePCElementTextTool(widget->getDrawWidgetProxy(), &m_scene, createTextAction, this);
    m_tools[FreehandCurveTool] = new pdf::PDFCreatePCElementFreehandCurveTool(widget->getDrawWidgetProxy(), &m_scene, createFreehandCurveAction, this);
    m_tools[AcceptMarkTool] = new pdf::PDFCreatePCElementImageTool(widget->getDrawWidgetProxy(), &m_scene, createAcceptMarkAction, acceptMarkContent, false, this);
    m_tools[RejectMarkTool] = new pdf::PDFCreatePCElementImageTool(widget->getDrawWidgetProxy(), &m_scene, createRejectMarkAction, rejectMarkContent, false, this);
    m_tools[RectangleTool] = new pdf::PDFCreatePCElementRectangleTool(widget->getDrawWidgetProxy(), &m_scene, createRectangleAction, false, this);
    m_tools[RoundedRectangleTool] = new pdf::PDFCreatePCElementRectangleTool(widget->getDrawWidgetProxy(), &m_scene, createRoundedRectangleAction, true, this);
    m_tools[HorizontalLineTool] = new pdf::PDFCreatePCElementLineTool(widget->getDrawWidgetProxy(), &m_scene, createHorizontalLineAction, true, false, this);
    m_tools[VerticalLineTool] = new pdf::PDFCreatePCElementLineTool(widget->getDrawWidgetProxy(), &m_scene, createVerticalLineAction, false, true, this);
    m_tools[LineTool] = new pdf::PDFCreatePCElementLineTool(widget->getDrawWidgetProxy(), &m_scene, createLineAction, false, false, this);
    m_tools[DotTool] = new pdf::PDFCreatePCElementDotTool(widget->getDrawWidgetProxy(), &m_scene, createDotAction, this);
    m_tools[ImageTool] = new pdf::PDFCreatePCElementImageTool(widget->getDrawWidgetProxy(), &m_scene, createSvgImageAction, QByteArray(), true, this);

    pdf::PDFCreatePCElementTool::setupQuickFillTools(qobject_cast<pdf::PDFCreatePCElementTool*>(m_tools[TextTool]), getMarkTools(), m_markSize);

    pdf::PDFToolManager* toolManager = widget->getToolManager();
    for (pdf::PDFWidgetTool* tool : m_tools)
    {
        toolManager->addTool(tool);
        connect(tool, &pdf::PDFWidgetTool::toolActivityChanged, this, &EditorPlugin::onToolActivityChanged);
    }

    m_widget->addInputInterface(&m_scene);
    m_widget->getDrawWidgetProxy()->registerDrawInterface(&m_scene);
    m_scene.setWidget(m_widget);
    connect(&m_scene, &pdf::PDFPageContentScene::sceneChanged, this, &EditorPlugin::onSceneChanged);
    connect(&m_scene, &pdf::PDFPageContentScene::selectionChanged, this, &EditorPlugin::onSceneSelectionChanged);
    connect(&m_scene, &pdf::PDFPageContentScene::editElementAtPointRequest, this, &EditorPlugin::onSceneEditElementAtPoint);
    connect(clearAction, &QAction::triggered, &m_scene, &pdf::PDFPageContentScene::clear);
    connect(undoAction, &QAction::triggered, this, &EditorPlugin::onUndoTriggered);
    connect(redoAction, &QAction::triggered, this, &EditorPlugin::onRedoTriggered);
    connect(activateAction, &QAction::triggered, this, &EditorPlugin::onSetActive);
    connect(createMultipleElementsAction, &QAction::triggered, this, &EditorPlugin::onCreateMultipleElementsTriggered);
    connect(createMultipleElementsAction, &QAction::triggered, this, &EditorPlugin::writeSettings);
    connect(m_widget->getDrawWidgetProxy(), &pdf::PDFDrawWidgetProxy::drawSpaceChanged, this, &EditorPlugin::onDrawSpaceChanged);
    connect(m_widget, &pdf::PDFWidget::sceneActivityChanged, this, &EditorPlugin::onSceneActivityChanged);

    readSettings();
    updateActions();
}

void EditorPlugin::setDocument(const pdf::PDFModifiedDocument& document)
{
    BaseClass::setDocument(document);

    if (document.hasReset())
    {
        clearUndoRedo();
        setActive(false);
        updateActions();
    }
}

std::vector<QAction*> EditorPlugin::getActions() const
{
    // Jakub Melka: all the actions are offered, so the page content editing and its
    // tools can be found in the menu of the application and not only in the toolbox,
    // which is displayed when the editing is already active. A null action creates
    // a separator both in the menu and in the toolbar of the plugin.
    std::vector<QAction*> result;

    result.push_back(m_actions[Activate]);
    result.push_back(nullptr);

    for (auto actionId : { Text, FreehandCurve, AcceptMark, RejectMark,
                           Rectangle, RoundedRectangle, HorizontalLine,
                           VerticalLine, Line, Dot, SvgImage })
    {
        result.push_back(m_actions[actionId]);
    }

    result.push_back(nullptr);
    result.push_back(m_actions[CreateMultipleElements]);
    result.push_back(nullptr);
    result.push_back(m_actions[Undo]);
    result.push_back(m_actions[Redo]);
    result.push_back(m_actions[Clear]);

    return result;
}

QString EditorPlugin::getPluginMenuName() const
{
    return tr("Ed&itor");
}

pdf::PDFPlugin::PluginMenuLocation EditorPlugin::getPluginMenuLocation() const
{
    return PluginMenuLocation::Edit;
}

std::vector<QAction*> EditorPlugin::getToolbarActions() const
{
    // Jakub Melka: only the activation of the page content editing is placed on the
    // toolbar - the tools would not fit on it. They are offered in the menu of the
    // plugin and in the toolbox, which is displayed while the editing is active.
    std::vector<QAction*> result;

    result.push_back(m_actions[Activate]);

    return result;
}

bool EditorPlugin::updatePageContent(pdf::PDFInteger pageIndex,
                                     const std::vector<const pdf::PDFPageContentElement*>& elements,
                                     pdf::PDFDocumentBuilder* builder)
{
    pdf::PDFColorConvertor convertor;
    const pdf::PDFPage* page = m_document->getCatalog()->getPage(pageIndex);
    const pdf::PDFEditedPageContent& editedPageContent = m_editedPageContent.at(pageIndex);

    QRectF mediaBox = page->getMediaBox();
    QRectF mediaBoxMM = page->getMediaBoxMM();

    pdf::PDFPageContentEditorContentStreamBuilder contentStreamBuilder(m_document);
    contentStreamBuilder.setFontDictionary(editedPageContent.getFontDictionary());
    contentStreamBuilder.setXObjectDictionary(editedPageContent.getXObjectDictionary());
    contentStreamBuilder.setGraphicStateDictionary(editedPageContent.getGraphicStateDictionary());
    contentStreamBuilder.setShadingDictionary(editedPageContent.getShadingDictionary());

    for (const pdf::PDFPageContentElement* element : elements)
    {
        const pdf::PDFPageContentElementEdited* editedElement = element->asElementEdited();
        const pdf::PDFPageContentElementRectangle* elementRectangle = element->asElementRectangle();
        const pdf::PDFPageContentElementLine* elementLine = element->asElementLine();
        const pdf::PDFPageContentElementDot* elementDot = element->asElementDot();
        const pdf::PDFPageContentElementFreehandCurve* elementFreehandCurve = element->asElementFreehandCurve();
        const pdf::PDFPageContentImageElement* elementImage = element->asElementImage();
        const pdf::PDFPageContentElementTextBox* elementTextBox = element->asElementTextBox();

        if (editedElement)
        {
            contentStreamBuilder.writeEditedElement(editedElement->getElement());
        }

        if (elementRectangle)
        {
            QRectF rect = elementRectangle->getRectangle();

            QPainterPath path;
            if (elementRectangle->isRounded())
            {
                qreal radius = qMin(rect.width(), rect.height()) * 0.25;
                path.addRoundedRect(rect, radius, radius, Qt::AbsoluteSize);
            }
            else
            {
                path.addRect(rect);
            }

            const bool stroke = elementRectangle->getPen().style() != Qt::NoPen;
            const bool fill = elementRectangle->getBrush().style() != Qt::NoBrush;
            contentStreamBuilder.writeStyledPath(path, elementRectangle->getPen(), elementRectangle->getBrush(), stroke, fill);
        }

        if (elementLine)
        {
            QLineF line = elementLine->getLine();
            QPainterPath path;
            path.moveTo(line.p1());
            path.lineTo(line.p2());

            contentStreamBuilder.writeStyledPath(path, elementLine->getPen(), elementLine->getBrush(), true, false);
        }

        if (elementDot)
        {
            QPen pen = elementDot->getPen();
            const qreal radius = pen.widthF() * 0.5;

            QPainterPath path;
            path.addEllipse(elementDot->getPoint(), radius, radius);

            contentStreamBuilder.writeStyledPath(path, Qt::NoPen, QBrush(pen.color()), false, true);
        }

        if (elementFreehandCurve)
        {
            QPainterPath path = elementFreehandCurve->getCurve();
            contentStreamBuilder.writeStyledPath(path, elementFreehandCurve->getPen(), elementFreehandCurve->getBrush(), true, false);
        }

        if (elementImage)
        {
            QImage image = elementImage->getImage();
            if (!image.isNull())
            {
                contentStreamBuilder.writeImage(image, elementImage->getRectangle());
            }
            else
            {
                // It is probably an SVG image
                pdf::PDFContentEditorPaintDevice paintDevice(&contentStreamBuilder, mediaBox, mediaBoxMM);
                QPainter painter(&paintDevice);

                QList<pdf::PDFRenderError> errors;
                pdf::PDFTextLayoutGetter textLayoutGetter(nullptr, pageIndex);
                elementImage->drawPage(&painter, &m_scene, pageIndex, nullptr, textLayoutGetter, QTransform(), convertor, errors);
            }
        }

        if (elementTextBox)
        {
            pdf::PDFContentEditorPaintDevice paintDevice(&contentStreamBuilder, mediaBox, mediaBoxMM);
            QPainter painter(&paintDevice);

            QList<pdf::PDFRenderError> errors;
            pdf::PDFTextLayoutGetter textLayoutGetter(nullptr, pageIndex);
            elementTextBox->drawPage(&painter, &m_scene, pageIndex, nullptr, textLayoutGetter, QTransform(), convertor, errors);
        }
    }

    QStringList errors = contentStreamBuilder.getErrors();
    contentStreamBuilder.clearErrors();

    if (!errors.empty())
    {
        const int errorCount = errors.size();
        if (errors.size() > 3)
        {
            errors.resize(3);
        }

        QString message = tr("Errors (%2) occured while creating content stream on page %3.<br>%1").arg(errors.join("<br>")).arg(errorCount).arg(pageIndex + 1);
        if (QMessageBox::question(m_dataExchangeInterface->getMainWindow(), tr("Error"), message, QMessageBox::Abort, QMessageBox::Ignore) == QMessageBox::Abort)
        {
            return false;
        }
    }

    pdf::PDFDictionaryBuilder fontDictionary = contentStreamBuilder.getFontDictionary();
    pdf::PDFDictionaryBuilder xobjectDictionary = contentStreamBuilder.getXObjectDictionary();
    pdf::PDFDictionaryBuilder graphicStateDictionary = contentStreamBuilder.getGraphicStateDictionary();
    pdf::PDFDictionaryBuilder shadingDictionary = contentStreamBuilder.getShadingDictionary();

    builder->replaceObjectsByReferences(fontDictionary);
    builder->replaceObjectsByReferences(xobjectDictionary);
    builder->replaceObjectsByReferences(graphicStateDictionary);
    builder->replaceObjectsByReferences(shadingDictionary);

    pdf::PDFArrayBuilder array;
    array.appendItem(pdf::PDFObject::createName("FlateDecode"));

    // Compress the content stream
    QByteArray compressedData = pdf::PDFFlateDecodeFilter::compress(contentStreamBuilder.getOutputContent());
    pdf::PDFDictionaryBuilder contentDictionary;
    contentDictionary.setEntry(pdf::PDFInplaceOrMemoryString("Length"), pdf::PDFObject::createInteger(compressedData.size()));
    contentDictionary.setEntry(pdf::PDFInplaceOrMemoryString("Filter"), pdf::PDFObject::createArray(qMove(array)));
    pdf::PDFObject contentObject = pdf::PDFObject::createStream(pdf::PDFStream(qMove(contentDictionary), qMove(compressedData)));

    pdf::PDFObject pageObject = builder->getObjectByReference(page->getPageReference());

    // The new resource dictionary is created from the current one (which can also
    // be inherited from the page tree), so resources, which are not regenerated by
    // the content stream builder - for example color spaces, patterns, shadings or
    // properties - are preserved. Only the regenerated categories are replaced.
    // The current resources cannot be merged by the merge operation below, because
    // they are usually an indirect object, which is replaced as a whole.
    pdf::PDFDictionaryBuilder resourcesDictionary;
    if (const pdf::PDFDictionary* currentResourcesDictionary = m_document->getDictionaryFromObject(page->getResources()))
    {
        resourcesDictionary = pdf::PDFDictionaryBuilder(*currentResourcesDictionary);
    }

    auto setResources = [&resourcesDictionary](const char* key, const pdf::PDFDictionaryBuilder& dictionary)
    {
        if (!dictionary.isEmpty())
        {
            resourcesDictionary.setEntry(pdf::PDFInplaceOrMemoryString(key),
                                         pdf::PDFObject::createDictionary(dictionary));
        }
    };

    setResources("Font", fontDictionary);
    setResources("XObject", xobjectDictionary);
    setResources("ExtGState", graphicStateDictionary);
    setResources("Shading", shadingDictionary);

    pdf::PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem("Resources");
    factory << resourcesDictionary;
    factory.endDictionaryItem();

    factory.beginDictionaryItem("Contents");
    factory << builder->addObject(std::move(contentObject));
    factory.endDictionaryItem();

    factory.endDictionary();

    pageObject = pdf::PDFObjectManipulator::merge(pageObject, factory.takeObject(), pdf::PDFObjectManipulator::RemoveNullObjects);
    builder->setObject(page->getPageReference(), std::move(pageObject));

    return true;
}

bool EditorPlugin::hasUnwrittenChanges() const
{
    // While the page content editing is active, the edited content is held
    // by the scene only - it is written into the document when the editing
    // is finished.
    return m_scene.isActive();
}

bool EditorPlugin::writeUnwrittenChanges()
{
    pdf::PDFTemporaryValueChange guard(&m_isSaving, true);
    return writePageContentToDocument();
}

bool EditorPlugin::save()
{
    pdf::PDFTemporaryValueChange guard(&m_isSaving, true);

    auto answer = QMessageBox::question(m_dataExchangeInterface->getMainWindow(), tr("Confirm Changes"), tr("The changes to the page content will be written to the document. Do you want to continue?"), QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel, QMessageBox::Cancel);

    if (answer == QMessageBox::Cancel)
    {
        return false;
    }

    if (answer == QMessageBox::Yes)
    {
        return writePageContentToDocument();
    }

    return true;
}

bool EditorPlugin::writePageContentToDocument()
{
    pdf::PDFDocumentModifier modifier(m_document);
    pdf::PDFDocumentBuilder* builder = modifier.getBuilder();

    std::set<pdf::PDFInteger> pageIndices;
    for (const auto& item : m_editedPageContent)
    {
        pageIndices.insert(item.first);
    }

    std::map<pdf::PDFInteger, std::vector<const pdf::PDFPageContentElement*>> elementsByPage = m_scene.getElementsByPage();
    for (pdf::PDFInteger pageIndex : pageIndices)
    {
        if (m_editedPageContent.count(pageIndex) == 0)
        {
            continue;
        }

        std::vector<const pdf::PDFPageContentElement*> elements;
        auto it = elementsByPage.find(pageIndex);
        if (it != elementsByPage.cend())
        {
            elements = std::move(it->second);
        }

        if (!updatePageContent(pageIndex, elements, builder))
        {
            return false;
        }

        modifier.markReset();
    }

    pdf::PDFTemporaryValueChange restoreGuard(&m_isUndoRedoInProgress, true);
    clearUndoRedo();
    m_scene.clear();
    m_editedPageContent.clear();

    if (modifier.finalize())
    {
        pdf::PDFDocument document = *modifier.getDocument();
        pdf::PDFOptimizer optimizer(pdf::PDFOptimizer::DereferenceSimpleObjects |
                                    pdf::PDFOptimizer::RemoveNullObjects |
                                    pdf::PDFOptimizer::RemoveUnusedObjects |
                                    pdf::PDFOptimizer::MergeIdenticalObjects |
                                    pdf::PDFOptimizer::ShrinkObjectStorage, nullptr);
        optimizer.setDocument(&document);
        optimizer.optimize();
        document = optimizer.takeOptimizedDocument();

        const pdf::PDFModifiedDocument::ModificationFlags flags = modifier.getFlags() | pdf::PDFModifiedDocument::PreserveUndoRedo;
        Q_EMIT m_widget->getToolManager()->documentModified(pdf::PDFModifiedDocument(pdf::PDFDocumentPointer(new pdf::PDFDocument(std::move(document))), nullptr, flags));
    }

    return true;
}

void EditorPlugin::onSceneActivityChanged()
{
    updateActions();
}

void EditorPlugin::onSceneChanged(bool graphicsOnly)
{
    if (!graphicsOnly && !m_isUndoRedoInProgress && !m_isSaving)
    {
        createUndoStep();
    }

    if (!graphicsOnly)
    {
        updateActions();
    }

    if (m_editorWidget)
    {
        m_editorWidget->updateItemsInListWidget();
    }

    updateGraphics();
}

void EditorPlugin::onSceneSelectionChanged()
{
    if (m_editorWidget && m_sceneSelectionChangeEnabled)
    {
        m_editorWidget->setSelection(m_scene.getSelectedElementIds());
    }
}

void EditorPlugin::onWidgetSelectionChanged()
{
    Q_ASSERT(m_editorWidget);

    pdf::PDFTemporaryValueChange guard(&m_sceneSelectionChangeEnabled, false);
    m_scene.setSelectedElementIds(m_editorWidget->getSelection());
}

pdf::PDFWidgetTool* EditorPlugin::getActiveTool()
{
    for (pdf::PDFWidgetTool* currentTool : m_tools)
    {
        if (currentTool->isActive())
        {
            return currentTool;
        }
    }

    return nullptr;
}

void EditorPlugin::onToolActivityChanged()
{
    if (m_editorWidget)
    {
        pdf::PDFWidgetTool* activeTool = getActiveTool();

        const pdf::PDFPageContentElement* element = nullptr;
        pdf::PDFCreatePCElementTool* tool = qobject_cast<pdf::PDFCreatePCElementTool*>(activeTool);
        if (tool)
        {
            element = tool->getElement();
        }

        m_editorWidget->loadStyleFromElement(element);
    }
}

void EditorPlugin::onSceneEditElement(const std::set<pdf::PDFInteger>& elements)
{
    if (elements.empty())
    {
        return;
    }

    pdf::PDFPageContentElement* element = nullptr;
    for (pdf::PDFInteger id : elements)
    {
        element = m_scene.getElementById(id);
        if (element)
        {
            break;
        }
    }

    if (!element)
    {
        return;
    }

    std::unique_ptr<pdf::PDFPageContentElement> clonedElement(element->clone());
    if (pdf::PDFPageContentEditorStyleSettings::showEditElementStyleDialog(m_dataExchangeInterface->getMainWindow(), clonedElement.get()))
    {
        if (clonedElement->asElementEdited())
        {
            pdf::PDFPageContentElementEdited* editedElement = dynamic_cast<pdf::PDFPageContentElementEdited*>(clonedElement.get());
            if (editedElement->getElement()->asText())
            {
                if (!updateTextElement(editedElement))
                {
                    return;
                }
            }
        }

        m_scene.replaceElement(clonedElement.release());
        updateGraphics();
    }
}

void EditorPlugin::onSceneEditSingleElement(pdf::PDFInteger elementId)
{
    onSceneEditElement({ elementId });
}

void EditorPlugin::onApplyChangesRequested()
{
    if (!m_scene.isActive())
    {
        return;
    }

    finishInlineTextEditing(true);

    {
        pdf::PDFTemporaryValueChange guard(&m_isSaving, true);
        if (!writePageContentToDocument())
        {
            return;
        }
    }

    setActive(false);

    if (QStatusBar* statusBar = m_dataExchangeInterface->getMainWindow()->findChild<QStatusBar*>())
    {
        statusBar->showMessage(tr("Changes were applied to the document. Save the document to keep them (File - Save)."), 10000);
    }
}

void EditorPlugin::onSceneEditElementAtPoint(const std::set<pdf::PDFInteger>& elements, pdf::PDFInteger pageIndex, QPointF pagePoint)
{
    if (!startInlineTextEditing(elements, pageIndex, pagePoint))
    {
        onSceneEditElement(elements);
    }
}

bool EditorPlugin::startInlineTextEditing(const std::set<pdf::PDFInteger>& elements, pdf::PDFInteger pageIndex, QPointF pagePoint)
{
    finishInlineTextEditing(true);

    const pdf::PDFWidgetSnapshot snapshot = m_widget->getDrawWidgetProxy()->getSnapshot();
    const pdf::PDFWidgetSnapshot::SnapshotItem* pageSnapshot = snapshot.getPageSnapshot(pageIndex);
    if (!pageSnapshot)
    {
        return false;
    }

    // The elements under the mouse are found by their bounding boxes, which are
    // tight for a small text, so all the elements of the page are searched by the
    // area of their characters. Elements are created in the order, in which they
    // are drawn, so the element with the highest identifier is the visible one.
    Q_UNUSED(elements);
    const std::set<pdf::PDFInteger> elementIds = m_scene.getElementIds();
    for (auto it = elementIds.rbegin(); it != elementIds.rend(); ++it)
    {
        const pdf::PDFPageContentElementEdited* editedElement = dynamic_cast<const pdf::PDFPageContentElementEdited*>(m_scene.getElementById(*it));
        if (!editedElement || editedElement->getPageIndex() != pageIndex)
        {
            continue;
        }

        const pdf::PDFEditedPageContentElementText* textElement = editedElement->getElement()->asText();
        if (!textElement || !textElement->getTransform().isInvertible())
        {
            continue;
        }

        const QTransform elementToPage = textElement->getTransform();
        pdf::PDFEditedPageContentElementText::TextRun run = textElement->findTextRun(elementToPage.inverted().map(pagePoint));
        if (!run.isValid())
        {
            continue;
        }

        // Only an upright horizontal text can be edited by a line editor
        const QTransform elementToWidget = elementToPage * pageSnapshot->pageToDeviceMatrix;
        const QTransform characterToWidget = run.matrix * elementToWidget;
        const QPointF origin = characterToWidget.map(QPointF(0.0, 0.0));
        const QPointF baseline = characterToWidget.map(QPointF(run.fontSize, 0.0)) - origin;
        const QPointF up = characterToWidget.map(QPointF(0.0, run.fontSize)) - origin;
        if (baseline.x() <= 0.0 || qAbs(baseline.y()) > 0.02 * baseline.x() || up.y() >= 0.0)
        {
            return false;
        }

        const QRectF rect = elementToWidget.map(run.boundingPolygon).boundingRect();
        const pdf::PDFReal fontHeight = QLineF(QPointF(0.0, 0.0), up).length();

        EditorPluginInlineTextEdit* editor = new EditorPluginInlineTextEdit(m_widget->getDrawWidget()->getWidget(), [this](bool accept) { finishInlineTextEditing(accept); });
        QFont font = editor->font();
        font.setPixelSize(qMax(1, qRound(fontHeight)));
        editor->setFont(font);
        editor->setFrame(false);
        editor->setStyleSheet(QStringLiteral("QLineEdit { background: white; color: black; border: 1px solid #2a7ae2; padding: 0px 1px; }"));
        editor->setText(run.text);

        const int height = qMax(qRound(rect.height()), editor->fontMetrics().height() + 4);
        const int top = qRound(rect.center().y() - height * 0.5);
        const int left = qRound(rect.left()) - 2;
        const int minimumWidth = qRound(rect.width()) + 4;
        auto updateEditorGeometry = [editor, top, left, height, minimumWidth]()
        {
            const QFontMetrics fontMetrics = editor->fontMetrics();
            const int textWidth = fontMetrics.horizontalAdvance(editor->text()) + 2 * fontMetrics.averageCharWidth() + 4;
            editor->setGeometry(left, top, qMax(minimumWidth, textWidth), height);
        };
        updateEditorGeometry();
        connect(editor, &QLineEdit::textChanged, editor, [updateEditorGeometry](const QString&) { updateEditorGeometry(); });

        m_inlineTextEditing.editor = editor;
        m_inlineTextEditing.elementId = *it;
        m_inlineTextEditing.run = std::move(run);
        m_inlineTextEditing.isFinishing = false;

        editor->show();
        editor->setFocus(Qt::MouseFocusReason);

        // As in a text editor, the double click selects the word under the cursor
        const QPoint widgetPoint = pageSnapshot->pageToDeviceMatrix.map(pagePoint).toPoint();
        editor->setCursorPosition(editor->cursorPositionAt(widgetPoint - editor->pos()));
        editor->cursorWordBackward(false);
        editor->cursorWordForward(true);

        return true;
    }

    return false;
}

void EditorPlugin::finishInlineTextEditing(bool accept)
{
    if (!m_inlineTextEditing.editor || m_inlineTextEditing.isFinishing)
    {
        return;
    }

    InlineTextEditing editing = m_inlineTextEditing;
    m_inlineTextEditing = InlineTextEditing();

    QLineEdit* editor = editing.editor;
    const QString text = editor->text();
    const bool hadFocus = editor->hasFocus();
    editor->hide();
    editor->deleteLater();

    if (hadFocus)
    {
        m_widget->getDrawWidget()->getWidget()->setFocus();
    }

    if (!accept || text == editing.run.text)
    {
        return;
    }

    pdf::PDFPageContentElement* element = m_scene.getElementById(editing.elementId);
    if (!element)
    {
        return;
    }

    std::unique_ptr<pdf::PDFPageContentElement> clonedElement(element->clone());
    pdf::PDFPageContentElementEdited* editedElement = dynamic_cast<pdf::PDFPageContentElementEdited*>(clonedElement.get());
    pdf::PDFEditedPageContentElementText* textElement = editedElement ? editedElement->getElement()->asText() : nullptr;
    if (!textElement)
    {
        return;
    }

    textElement->setItemsAsText(textElement->replaceTextRun(editing.run, text));

    if (!updateTextElement(editedElement))
    {
        QMessageBox::critical(m_dataExchangeInterface->getMainWindow(), tr("Error"), tr("The text cannot be changed."));
        return;
    }

    // Text of a filled form is often clipped by the rectangle of the form field.
    // A longer text would be cut off, so the clip path is enlarged to contain it.
    pdf::PDFEditedPageContentElementText* updatedTextElement = editedElement->getElement()->asText();
    const QPainterPath& clipPath = updatedTextElement->getClipPath();
    const QRectF charactersRect = updatedTextElement->getCharactersBoundingRect();
    if (!clipPath.isEmpty() && charactersRect.isValid() && !clipPath.contains(charactersRect))
    {
        QPainterPath textRectPath;
        textRectPath.addRect(charactersRect);
        updatedTextElement->setClipPath(clipPath.united(textRectPath));
    }

    m_scene.replaceElement(clonedElement.release());
    updateGraphics();
}

void EditorPlugin::onPenChanged(const QPen& pen)
{
    if (pdf::PDFCreatePCElementTool* activeTool = qobject_cast<pdf::PDFCreatePCElementTool*>(getActiveTool()))
    {
        activeTool->setPen(pen);
    }
}

void EditorPlugin::onBrushChanged(const QBrush& brush)
{
    if (pdf::PDFCreatePCElementTool* activeTool = qobject_cast<pdf::PDFCreatePCElementTool*>(getActiveTool()))
    {
        activeTool->setBrush(brush);
    }
}

std::vector<pdf::PDFCreatePCElementTool*> EditorPlugin::getMarkTools() const
{
    std::vector<pdf::PDFCreatePCElementTool*> markTools;
    for (pdf::PDFWidgetTool* tool : { m_tools[AcceptMarkTool], m_tools[RejectMarkTool] })
    {
        if (pdf::PDFCreatePCElementTool* markTool = qobject_cast<pdf::PDFCreatePCElementTool*>(tool))
        {
            markTools.push_back(markTool);
        }
    }
    return markTools;
}

void EditorPlugin::onMarkSizeChanged(pdf::PDFReal size)
{
    m_markSize = size;
    pdf::PDFCreatePCElementTool::setMarkSize(&m_scene, getMarkTools(), m_markSize);
}

void EditorPlugin::onFontChanged(const QFont& font)
{
    if (pdf::PDFCreatePCElementTool* activeTool = qobject_cast<pdf::PDFCreatePCElementTool*>(getActiveTool()))
    {
        activeTool->setFont(font);
    }
}

void EditorPlugin::onAlignmentChanged(Qt::Alignment alignment)
{
    if (pdf::PDFCreatePCElementTool* activeTool = qobject_cast<pdf::PDFCreatePCElementTool*>(getActiveTool()))
    {
        activeTool->setAlignment(alignment);
    }
}

void EditorPlugin::onTextAngleChanged(pdf::PDFReal angle)
{
    if (pdf::PDFCreatePCElementTool* activeTool = qobject_cast<pdf::PDFCreatePCElementTool*>(getActiveTool()))
    {
        activeTool->setTextAngle(angle);
    }
}

void EditorPlugin::setActive(bool active)
{
    if (!active)
    {
        finishInlineTextEditing(true);
    }

    if (m_scene.isActive() != active)
    {
        // Abort active tool, if we are deactivating the plugin
        if (!active)
        {
            if (pdf::PDFWidgetTool* tool = m_widget->getToolManager()->getActiveTool())
            {
                auto it = std::find(m_tools.cbegin(), m_tools.cend(), tool);
                if (it != m_tools.cend())
                {
                    m_widget->getToolManager()->setActiveTool(nullptr);
                }
            }
        }

        m_scene.setActive(active);
        if (!active)
        {
            clearUndoRedo();
            m_scene.clear();
            m_editedPageContent.clear();
        }
        else
        {
            clearUndoRedo();
            updateDockWidget();
            pdf::PDFTemporaryValueChange guard(&m_isUndoRedoInProgress, true);
            updateEditedPages();
            initializeUndoRedo();
        }

        m_actions[Activate]->setChecked(active);
        updateActions();

        // If editor is not active, remove the widget
        if (m_editorWidget && !active)
        {
            delete m_editorWidget;
            m_editorWidget = nullptr;
        }
    }
}

void EditorPlugin::onSetActive(bool active)
{
    if (m_scene.isActive() && !active && !save())
    {
        updateActions();
        m_actions[Activate]->setChecked(true);
        return;
    }

    setActive(active);
}

void EditorPlugin::onCreateMultipleElementsTriggered(bool enabled)
{
    for (pdf::PDFWidgetTool* tool : m_tools)
    {
        if (pdf::PDFCreatePCElementTool* createTool = qobject_cast<pdf::PDFCreatePCElementTool*>(tool))
        {
            createTool->setMultipleElementCreationEnabled(enabled);
        }
    }
}

void EditorPlugin::readSettings()
{
    QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());

    settings.beginGroup("EditorPlugin");
    const bool createMultipleElements = settings.value("CreateMultipleElements", false).toBool();
    settings.endGroup();

    m_actions[CreateMultipleElements]->setChecked(createMultipleElements);
    onCreateMultipleElementsTriggered(createMultipleElements);
}

void EditorPlugin::writeSettings()
{
    QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());

    settings.beginGroup("EditorPlugin");
    settings.setValue("CreateMultipleElements", m_actions[CreateMultipleElements]->isChecked());
    settings.endGroup();
}

void EditorPlugin::updateActions()
{
    m_actions[Activate]->setEnabled(m_document);

    if (!m_scene.isActive() || !m_document)
    {
        // Inactive scene - disable all except activate action and the settings
        // of the creation tools, which can be changed at any time
        for (QAction* action : m_actions)
        {
            if (action == m_actions[Activate])
            {
                action->setEnabled(m_widget && !m_widget->isAnySceneActive(&m_scene));
                continue;
            }

            if (action == m_actions[CreateMultipleElements])
            {
                continue;
            }

            action->setEnabled(false);
        }

        return;
    }

    const bool isSceneNonempty = !m_scene.isEmpty();
    const bool canUndo = !m_isSaving && !m_isUndoRedoInProgress && m_undoStates.size() > 1;
    const bool canRedo = !m_isSaving && !m_isUndoRedoInProgress && !m_redoStates.empty();

    // Tool actions
    for (auto actionId : { Text, FreehandCurve, AcceptMark, RejectMark,
                           Rectangle, RoundedRectangle, HorizontalLine,
                           VerticalLine, Line, Dot, SvgImage })
    {
        m_actions[actionId]->setEnabled(true);
    }

    m_actions[Undo]->setEnabled(canUndo);
    m_actions[Redo]->setEnabled(canRedo);

    // Clear action
    QAction* clearAction = m_actions[Clear];
    clearAction->setEnabled(isSceneNonempty);
}

void EditorPlugin::clearUndoRedo()
{
    m_undoStates.clear();
    m_redoStates.clear();
}

void EditorPlugin::initializeUndoRedo()
{
    clearUndoRedo();
    m_undoStates.emplace_back(m_scene.captureState());
}

void EditorPlugin::createUndoStep()
{
    m_undoStates.emplace_back(m_scene.captureState());
    m_redoStates.clear();

    while (m_undoStates.size() > MAX_UNDO_STEPS)
    {
        m_undoStates.erase(m_undoStates.begin());
    }
}

pdf::PDFPageContentScene::SceneState EditorPlugin::copySceneState(const pdf::PDFPageContentScene::SceneState& state) const
{
    pdf::PDFPageContentScene::SceneState copy;
    copy.selectedElementIds = state.selectedElementIds;
    copy.elements.reserve(state.elements.size());

    for (const auto& element : state.elements)
    {
        copy.elements.emplace_back(element->clone());
    }

    return copy;
}

void EditorPlugin::onUndoTriggered()
{
    if (m_undoStates.size() < 2)
    {
        return;
    }

    {
        pdf::PDFTemporaryValueChange guard(&m_isUndoRedoInProgress, true);
        m_redoStates.emplace_back(std::move(m_undoStates.back()));
        m_undoStates.pop_back();
        while (m_redoStates.size() > MAX_REDO_STEPS)
        {
            m_redoStates.erase(m_redoStates.begin());
        }

        m_scene.restoreState(copySceneState(m_undoStates.back()));
    }

    updateActions();
}

void EditorPlugin::onRedoTriggered()
{
    if (m_redoStates.empty())
    {
        return;
    }

    {
        pdf::PDFTemporaryValueChange guard(&m_isUndoRedoInProgress, true);
        pdf::PDFPageContentScene::SceneState state = std::move(m_redoStates.back());
        m_redoStates.pop_back();
        m_scene.restoreState(copySceneState(state));
        m_undoStates.emplace_back(std::move(state));
        while (m_undoStates.size() > MAX_UNDO_STEPS)
        {
            m_undoStates.erase(m_undoStates.begin());
        }
    }

    updateActions();
}

void EditorPlugin::updateGraphics()
{
    if (m_widget)
    {
        m_widget->getDrawWidget()->getWidget()->update();
    }
}

void EditorPlugin::updateDockWidget()
{
    if (m_editorWidget)
    {
        return;
    }

    m_editorWidget = new pdf::PDFPageContentEditorWidget(m_dataExchangeInterface->getMainWindow());
    m_editorWidget->setAllowedAreas(Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea);
    m_dataExchangeInterface->getMainWindow()->addDockWidget(Qt::RightDockWidgetArea, m_editorWidget, Qt::Vertical);
    m_editorWidget->setFloating(false);
    m_editorWidget->setWindowTitle(tr("Editor Toolbox"));
    m_editorWidget->setScene(&m_scene);
    connect(m_editorWidget, &pdf::PDFPageContentEditorWidget::operationTriggered, &m_scene, &pdf::PDFPageContentScene::performOperation);
    connect(m_editorWidget, &pdf::PDFPageContentEditorWidget::itemSelectionChangedByUser, this, &EditorPlugin::onWidgetSelectionChanged);
    connect(m_editorWidget, &pdf::PDFPageContentEditorWidget::editElementRequest, this, &EditorPlugin::onSceneEditSingleElement);

    // Writing of the changes finishes the editing and deletes the toolbox, so it
    // must not be done, while the signal of the button of the toolbox is emitted.
    m_editorWidget->setApplyChangesButtonVisible(true);
    connect(m_editorWidget, &pdf::PDFPageContentEditorWidget::applyChangesRequested, this, &EditorPlugin::onApplyChangesRequested, Qt::QueuedConnection);

    m_editorWidget->getToolButtonForOperation(static_cast<int>(pdf::PDFPageContentElementManipulator::Operation::AlignTop))->setIcon(QIcon(":/resources/pce-align-top.svg"));
    m_editorWidget->getToolButtonForOperation(static_cast<int>(pdf::PDFPageContentElementManipulator::Operation::AlignCenterVertically))->setIcon(QIcon(":/resources/pce-align-v-center.svg"));
    m_editorWidget->getToolButtonForOperation(static_cast<int>(pdf::PDFPageContentElementManipulator::Operation::AlignBottom))->setIcon(QIcon(":/resources/pce-align-bottom.svg"));
    m_editorWidget->getToolButtonForOperation(static_cast<int>(pdf::PDFPageContentElementManipulator::Operation::AlignLeft))->setIcon(QIcon(":/resources/pce-align-left.svg"));
    m_editorWidget->getToolButtonForOperation(static_cast<int>(pdf::PDFPageContentElementManipulator::Operation::AlignCenterHorizontally))->setIcon(QIcon(":/resources/pce-align-h-center.svg"));
    m_editorWidget->getToolButtonForOperation(static_cast<int>(pdf::PDFPageContentElementManipulator::Operation::AlignRight))->setIcon(QIcon(":/resources/pce-align-right.svg"));
    m_editorWidget->getToolButtonForOperation(static_cast<int>(pdf::PDFPageContentElementManipulator::Operation::SetSameHeight))->setIcon(QIcon(":/resources/pce-same-height.svg"));
    m_editorWidget->getToolButtonForOperation(static_cast<int>(pdf::PDFPageContentElementManipulator::Operation::SetSameWidth))->setIcon(QIcon(":/resources/pce-same-width.svg"));
    m_editorWidget->getToolButtonForOperation(static_cast<int>(pdf::PDFPageContentElementManipulator::Operation::SetSameSize))->setIcon(QIcon(":/resources/pce-same-size.svg"));
    m_editorWidget->getToolButtonForOperation(static_cast<int>(pdf::PDFPageContentElementManipulator::Operation::CenterHorizontally))->setIcon(QIcon(":/resources/pce-center-h.svg"));
    m_editorWidget->getToolButtonForOperation(static_cast<int>(pdf::PDFPageContentElementManipulator::Operation::CenterVertically))->setIcon(QIcon(":/resources/pce-center-v.svg"));
    m_editorWidget->getToolButtonForOperation(static_cast<int>(pdf::PDFPageContentElementManipulator::Operation::CenterHorAndVert))->setIcon(QIcon(":/resources/pce-center-vh.svg"));
    m_editorWidget->getToolButtonForOperation(static_cast<int>(pdf::PDFPageContentElementManipulator::Operation::LayoutVertically))->setIcon(QIcon(":/resources/pce-layout-v.svg"));
    m_editorWidget->getToolButtonForOperation(static_cast<int>(pdf::PDFPageContentElementManipulator::Operation::LayoutHorizontally))->setIcon(QIcon(":/resources/pce-layout-h.svg"));
    m_editorWidget->getToolButtonForOperation(static_cast<int>(pdf::PDFPageContentElementManipulator::Operation::LayoutForm))->setIcon(QIcon(":/resources/pce-layout-form.svg"));
    m_editorWidget->getToolButtonForOperation(static_cast<int>(pdf::PDFPageContentElementManipulator::Operation::LayoutGrid))->setIcon(QIcon(":/resources/pce-layout-grid.svg"));

    for (QAction* action : m_actions)
    {
        m_editorWidget->addAction(action);
    }

    // The most used tools for filling of forms are always at the top of the toolbox
    m_editorWidget->addQuickAction(m_actions[Text], tr("Text"));
    m_editorWidget->addQuickAction(m_actions[AcceptMark], tr("Check"));
    m_editorWidget->addQuickAction(m_actions[RejectMark], tr("X"));
    m_editorWidget->setMarkSize(m_markSize);
    connect(m_editorWidget, &pdf::PDFPageContentEditorWidget::markSizeChanged, this, &EditorPlugin::onMarkSizeChanged);

    connect(m_editorWidget, &pdf::PDFPageContentEditorWidget::penChanged, this, &EditorPlugin::onPenChanged);
    connect(m_editorWidget, &pdf::PDFPageContentEditorWidget::brushChanged, this, &EditorPlugin::onBrushChanged);
    connect(m_editorWidget, &pdf::PDFPageContentEditorWidget::fontChanged, this, &EditorPlugin::onFontChanged);
    connect(m_editorWidget, &pdf::PDFPageContentEditorWidget::alignmentChanged, this, &EditorPlugin::onAlignmentChanged);
    connect(m_editorWidget, &pdf::PDFPageContentEditorWidget::textAngleChanged, this, &EditorPlugin::onTextAngleChanged);
}

void EditorPlugin::updateEditedPages()
{
    if (!m_scene.isActive() || m_isSaving)
    {
        // Editor is not active or we are saving the document
        return;
    }

    std::vector<pdf::PDFInteger> currentPages = m_widget->getDrawWidget()->getCurrentPages();
    for (pdf::PDFInteger pageIndex : currentPages)
    {
        if (m_editedPageContent.count(pageIndex))
        {
            continue;
        }

        const pdf::PDFPage* page = m_document->getCatalog()->getPage(pageIndex);
        auto cms = m_widget->getDrawWidgetProxy()->getCMSManager()->getCurrentCMS();
        pdf::PDFPageContentEditorProcessor processor(page,
                                                     m_document,
                                                     m_widget->getDrawWidgetProxy()->getFontCache(),
                                                     m_widget->getDrawWidgetProxy()->getIccProfileCache(),
                                                     cms.data(),
                                                     m_widget->getDrawWidgetProxy()->getOptionalContentActivity(),
                                                     QTransform(),
                                                     pdf::PDFMeshQualitySettings());

        QList<pdf::PDFRenderError> errors = processor.processContents();
        Q_UNUSED(errors);

        m_editedPageContent[pageIndex] = processor.takeEditedPageContent();

        size_t elementCount = m_editedPageContent[pageIndex].getElementCount();
        for (size_t i = 0; i < elementCount; ++i)
        {
            pdf::PDFEditedPageContentElement* element = m_editedPageContent[pageIndex].getElement(i);
            pdf::PDFPageContentElementEdited* editedElement = new pdf::PDFPageContentElementEdited(element);
            editedElement->setPageIndex(pageIndex);
            m_scene.addElement(editedElement);
        }
    }
}

bool EditorPlugin::updateTextElement(pdf::PDFPageContentElementEdited* element)
{
    pdf::PDFPageContentElementEdited* elementEdited = dynamic_cast<pdf::PDFPageContentElementEdited*>(element);
    if (!elementEdited)
    {
        return false;
    }

    pdf::PDFEditedPageContentElementText* targetTextElement = elementEdited->getElement()->asText();

    if (!targetTextElement)
    {
        return false;
    }

    pdf::PDFDocumentModifier modifier(m_document);
    pdf::PDFDocumentBuilder* builder = modifier.getBuilder();

    if (!updatePageContent(element->getPageIndex(), { element }, builder))
    {
        return false;
    }

    if (modifier.finalize())
    {
        pdf::PDFDocument* document = modifier.getDocument().get();

        const pdf::PDFPage* page = document->getCatalog()->getPage(element->getPageIndex());
        auto cms = m_widget->getDrawWidgetProxy()->getCMSManager()->getCurrentCMS();
        pdf::PDFFontCache fontCache(64, 64);
        pdf::PDFICCProfileCache iccProfileCache;
        pdf::PDFOptionalContentActivity activity(document, pdf::OCUsage::View, nullptr);
        fontCache.setDocument(pdf::PDFModifiedDocument(document, &activity));
        iccProfileCache.setDocument(pdf::PDFModifiedDocument(document, &activity));
        pdf::PDFPageContentEditorProcessor processor(page, document, &fontCache, &iccProfileCache, cms.data(), &activity, QTransform(), pdf::PDFMeshQualitySettings());

        QList<pdf::PDFRenderError> errors = processor.processContents();
        Q_UNUSED(errors);

        pdf::PDFEditedPageContent content = processor.takeEditedPageContent();
        if (content.getElementCount() == 1)
        {
            pdf::PDFEditedPageContentElement* sourceElement = content.getElement(0);
            pdf::PDFEditedPageContentElementText* sourceElementText = sourceElement->asText();
            if (!sourceElementText)
            {
                return false;
            }
            targetTextElement->setState(sourceElementText->getState());
            targetTextElement->setTextPath(sourceElementText->getTextPath());
            targetTextElement->setItems(sourceElementText->getItems());
            targetTextElement->setTransform(sourceElementText->getTransform());
            targetTextElement->setClipPath(sourceElementText->getClipPath());

            // The font keys of the processed page can differ from the keys of the target
            // element (fonts are written under the keys of the page resources), so the
            // font resources and the text items as text must correspond to each other.
            // The processed document is temporary - font objects created only in it
            // (for example a fallback font) are not valid in the edited document.
            targetTextElement->setFontResources(pdf::PDFEditedPageContentElementText::getFontResourcesValidInDocument(sourceElementText->getFontResources(), document, m_document));
            targetTextElement->setItemsAsText(sourceElementText->getItemsAsText());
            targetTextElement->setCharacterGeometries(sourceElementText->getCharacterGeometries());
        }
        else
        {
            return false;
        }
    }

    return true;
}

void EditorPlugin::onDrawSpaceChanged()
{
    // The line editor would not be placed over its text anymore
    finishInlineTextEditing(true);

    const size_t elementCount = m_scene.getElementIds().size();
    pdf::PDFTemporaryValueChange guard(&m_isUndoRedoInProgress, true);
    updateEditedPages();

    if (m_scene.getElementIds().size() != elementCount)
    {
        initializeUndoRedo();
        updateActions();
    }
}

}
