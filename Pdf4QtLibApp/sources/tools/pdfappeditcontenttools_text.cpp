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

// Edit Content, stage E2, package P22 (text on the canvas): the tools Text and typing, the actions of the text.

#include "pdfappeditcontenttools_text.h"

#include "pdfappeditcontentcontext.h"
#include "pdfappeditcontentkeyboard.h"
#include "pdfappeditcontentregistry.h"
#include "pdfappeditcontentscene.h"
#include "pdfappeditcontentselection.h"
#include "pdfappeditcontenttextedit.h"
#include "pdfappeditcontentview.h"
#include "pdfdocumenttoolgui.h"

#include "pdfcontentcommands_text.h"
#include "pdfcontenteditsession.h"
#include "pdfpainterutils.h"
#include "pdfthememanager.h"

#include <QApplication>
#include <QCursor>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPen>
#include <QPointer>

#include <algorithm>
#include <cmath>

namespace pdf
{

/// Helpers of the tools and actions of the text
class PDFAppEditContentTextToolsHelper
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentTextToolsHelper)

public:
    PDFAppEditContentTextToolsHelper() = delete;

    /// The text objects of the changeable selection (the order of the selection)
    static std::vector<PDFContentNodeReference> getSelectedTexts(const PDFAppEditContentContext* context)
    {
        std::vector<PDFContentNodeReference> texts;
        const PDFContentContainerPointer container = context ? context->getContainer() : PDFContentContainerPointer();
        if (!container)
        {
            return texts;
        }
        for (const PDFContentNodeReference& node : context->getChangeableSelection())
        {
            const PDFContentNodePointer pointer = node.container == container->getKey() ? container->getNode(node.node) : PDFContentNodePointer();
            if (pointer && pointer->getKind() == PDFContentNodeKind::TextObject)
            {
                texts.push_back(node);
            }
        }
        return texts;
    }

    /// The selection holds a text object (also a locked one: the row is shown, disabled)
    static bool hasSelectedText(const PDFAppEditContentContext* context)
    {
        const PDFContentContainerPointer container = context ? context->getContainer() : PDFContentContainerPointer();
        if (!container)
        {
            return false;
        }
        for (const PDFContentNodeReference& node : context->getSelection()->getNodes())
        {
            const PDFContentNodePointer pointer = node.container == container->getKey() ? container->getNode(node.node) : PDFContentNodePointer();
            if (pointer && pointer->getKind() == PDFContentNodeKind::TextObject)
            {
                return true;
            }
        }
        return false;
    }

    /// The tag of the marked content, which holds the text (the nearest MarkedContent with an MCID above it); empty = none.
    /// The walk up is bounded by the depth of the tree (PDFContentContainer::MAXIMUM_DEPTH).
    static QByteArray getTag(const PDFContentContainer& container, PDFContentNodeId node)
    {
        PDFContentNodePointer parent = container.getParent(node);
        for (int depth = 0; parent && depth <= PDFContentContainer::MAXIMUM_DEPTH; ++depth)
        {
            if (parent->getKind() == PDFContentNodeKind::MarkedContent && parent->getData().mcid)
            {
                return parent->getData().tag;
            }
            parent = container.getParent(parent->getId());
        }
        return QByteArray();
    }

    static QPen getAccentPen(qreal width, Qt::PenStyle style = Qt::SolidLine)
    {
        QPen pen(PDFThemeManager::getInstance()->getColor(PDFThemeColors::BgAccent));
        pen.setCosmetic(true);
        pen.setWidthF(width);
        pen.setStyle(style);
        return pen;
    }
};

// ---------------------------------------------------------------- PDFAppEditContentTextEditTool

PDFAppEditContentTextEditTool::PDFAppEditContentTextEditTool(PDFAppEditContentContext* context) :
    PDFAppEditContentTool(context)
{
}

PDFAppEditContentTextEditTool::~PDFAppEditContentTextEditTool() = default;

PDFAppEditContentTextEditor* PDFAppEditContentTextEditTool::getEditor() const
{
    return PDFAppEditContentTextEditor::get(getContext());
}

void PDFAppEditContentTextEditTool::activate(const PDFAppEditContentToolRequest& request)
{
    PDFAppEditContentTextEditor* editor = getEditor();
    if (!editor)
    {
        return;
    }

    // The caret at the pointer, when it is over the canvas (a double click), else at the end of the text (Enter)
    std::optional<QPointF> point;
    if (PDFAppEditContentView* view = getContext()->getView())
    {
        const QPoint position = view->viewport()->mapFromGlobal(QCursor::pos());
        if (view->viewport()->rect().contains(position) && view->underMouse())
        {
            point = view->mapToScene(position);
        }
    }

    QPointer<PDFAppEditContentTextEditor> guard(editor);
    if (!editor->beginTyping(request.target, point) && guard && isAlive())
    {
        // Nothing to type in (typing disabled, the text locked or gone): the tool must not switch inside of its activation
        editor->requestSelectTool();
    }
    if (isAlive())
    {
        update();
    }
}

void PDFAppEditContentTextEditTool::deactivate()
{
    if (PDFAppEditContentTextEditor* editor = getEditor())
    {
        editor->endTyping();
    }
}

bool PDFAppEditContentTextEditTool::keyPress(QKeyEvent* event)
{
    if (event->key() == Qt::Key_Escape)
    {
        // Esc ends typing, the changes stay (zadani_gui.md 4.17); a value typed into a card and not confirmed is a step
        // of the characters it was typed for, before typing ends (R10-11; its slots may close the tool)
        getContext()->commitPendingEdits();
        if (!isAlive())
        {
            return true;
        }
        if (PDFAppEditContentTextEditor* editor = getEditor())
        {
            editor->endTyping();
        }
        if (isAlive())
        {
            getController()->activateSelectTool();
        }
        return true;
    }

    PDFAppEditContentTextEditor* editor = getEditor();
    return editor && editor->isTyping() && editor->keyPress(event);
}

bool PDFAppEditContentTextEditTool::cancel()
{
    // Esc of the shell: the pending values of the cards first (R10-11: never applied later to another target), then
    // typing ends, the controller returns to Select
    getContext()->commitPendingEdits();
    if (!isAlive())
    {
        return true;
    }
    if (PDFAppEditContentTextEditor* editor = getEditor())
    {
        editor->endTyping();
    }
    return false;
}

QString PDFAppEditContentTextEditTool::getTypingStatusText(const PDFAppEditContentTextEditor* editor)
{
    if (!editor || !editor->isTyping())
    {
        return QString();
    }

    // R10-4: the first mark is read directly (the marks are sorted positions), no loop over the items
    const PDFContentTextModel& model = editor->getModel();
    const std::vector<PDFContentTextModelItem>& items = model.getItems();
    const std::vector<size_t>& withoutFont = editor->getWithoutFontItems();
    if (!withoutFont.empty() && withoutFont.front() < items.size())
    {
        return tr("“%1” cannot be written · no font contains it · select it and choose another font, or delete it").arg(items[withoutFont.front()].text);
    }

    const std::vector<size_t>& fallback = editor->getFallbackItems();
    if (!fallback.empty() && fallback.front() < items.size())
    {
        const QString fontName = model.getRangeState(0, model.getItemCount()).fontName.value_or(QString());
        return tr("“%1” is not in the embedded font %2 · written with a fallback font").arg(items[fallback.front()].text, fontName);
    }

    if (const std::optional<size_t> glyph = editor->getSelectedGlyphWithoutUnicode())
    {
        // R11-16 (frame -text-no-unicode): the font and its resource name, "Calibri (F2)"
        const QString glyphFont = getGlyphFontName(model, *glyph);
        return tr("Glyph %1 of %2 has no Unicode value · it is drawn from the font outline and stays in the text").arg(items[*glyph].cid).arg(glyphFont);
    }

    const auto [first, count] = editor->getSelection();
    if (count > 0)
    {
        // R13-6: counted as the card Selection counts them
        const int characters = PDFAppEditContentTextEditor::getCharacterCount(editor->getModel(), first, count);
        return tr("%Ln character(s) selected · type to replace them · Ctrl+C copies · the Text card changes only the selection", nullptr, characters);
    }
    return tr("Typing in the text · Enter starts a new line · the rest of the line moves · Esc finishes");
}

QString PDFAppEditContentTextEditTool::getGlyphFontName(const PDFContentTextModel& model, size_t item)
{
    if (item >= model.getItemCount())
    {
        return QString();
    }
    QString name = model.getRangeState(item, 1).fontName.value_or(QString());
    const size_t run = model.getItems()[item].run;
    if (run < model.getRuns().size() && model.getRuns()[run].symbolicState)
    {
        // The name of the font resource of Tf (frame -text-no-unicode: "Calibri (F2)")
        const QByteArray resource = model.getRuns()[run].symbolicState->getSource(PDFContentStateProperty::Font).resourceName;
        if (!resource.isEmpty())
        {
            name = name.isEmpty() ? QString::fromLatin1(resource) : tr("%1 (%2)").arg(name, QString::fromLatin1(resource));
        }
    }
    return name;
}

QString PDFAppEditContentTextEditTool::getStatusText() const
{
    return getTypingStatusText(getEditor());
}

QString PDFAppEditContentTextEditTool::getModeLabel() const
{
    const PDFAppEditContentTextEditor* editor = getEditor();
    return editor && editor->isTyping() ? tr("Typing in the text") : QString();
}

QCursor PDFAppEditContentTextEditTool::getCursor(const QPointF& scenePoint) const
{
    Q_UNUSED(scenePoint);
    return QCursor(Qt::IBeamCursor);
}

PDFAppToolCommandState PDFAppEditContentTextEditTool::getApplicationCommandState(const QString& commandId) const
{
    const PDFAppEditContentTextEditor* editor = getEditor();
    return editor ? editor->getCommandState(commandId) : PDFAppToolCommandState::NotHandled;
}

void PDFAppEditContentTextEditTool::handleApplicationCommand(const QString& commandId)
{
    if (PDFAppEditContentTextEditor* editor = getEditor())
    {
        editor->handleCommand(commandId);
    }
}

// ---------------------------------------------------------------- PDFAppEditContentTextTool

PDFAppEditContentTextTool::PDFAppEditContentTextTool(PDFAppEditContentContext* context) :
    PDFAppEditContentTool(context)
{
}

PDFAppEditContentTextTool::~PDFAppEditContentTextTool() = default;

PDFAppEditContentTextEditor* PDFAppEditContentTextTool::getEditor() const
{
    return PDFAppEditContentTextEditor::get(getContext());
}

void PDFAppEditContentTextTool::deactivate()
{
    m_isPressed = false;
    if (PDFAppEditContentTextEditor* editor = getEditor())
    {
        editor->endTyping();
    }
}

void PDFAppEditContentTextTool::mousePress(QMouseEvent* event, const QPointF& scenePoint)
{
    if (event->button() != Qt::LeftButton)
    {
        return;
    }
    if (PDFAppEditContentTextEditor* editor = getEditor())
    {
        // A pending new text, which got no character, ends at a press elsewhere
        editor->cancelNewText();
    }
    m_isPressed = true;
    m_pressPoint = scenePoint;
    m_currentPoint = scenePoint;
    update();
}

void PDFAppEditContentTextTool::mouseMove(QMouseEvent* event, const QPointF& scenePoint)
{
    Q_UNUSED(event);
    if (m_isPressed)
    {
        m_currentPoint = scenePoint;
        update();
    }
}

QRectF PDFAppEditContentTextTool::getDragRectangle() const
{
    if (!m_isPressed)
    {
        return QRectF();
    }

    // A drag shorter than the drag distance of the system is a click
    const PDFAppEditContentScene* scene = getContext()->getScene();
    const qreal pixelSize = scene ? scene->getPixelSize() : 1.0;
    const QRectF rectangle = QRectF(m_pressPoint, m_currentPoint).normalized();
    if (rectangle.width() < QApplication::startDragDistance() * pixelSize)
    {
        return QRectF();
    }
    return rectangle;
}

void PDFAppEditContentTextTool::mouseRelease(QMouseEvent* event, const QPointF& scenePoint)
{
    if (event->button() != Qt::LeftButton || !m_isPressed)
    {
        return;
    }

    m_currentPoint = scenePoint;
    const QRectF block = getDragRectangle();
    m_isPressed = false;
    PDFAppEditContentTextEditor* editor = getEditor();
    if (!editor)
    {
        return;
    }

    // A click: a line growing at the point (its base line); a drag: a block of the width, the first base line one size
    // below its top edge (the y axis of the page goes up)
    if (block.isNull())
    {
        editor->startNewText(scenePoint, std::nullopt);
    }
    else
    {
        editor->startNewText(QPointF(block.left(), block.bottom() - PDFAppEditContentTextEditor::NEW_TEXT_FONT_SIZE), block.width());
    }
    if (isAlive())
    {
        update();
    }
}

bool PDFAppEditContentTextTool::keyPress(QKeyEvent* event)
{
    PDFAppEditContentTextEditor* editor = getEditor();
    if (!editor)
    {
        return false;
    }

    if (event->key() == Qt::Key_Escape)
    {
        const bool isWorking = editor->isTyping() || editor->isNewTextPending() || m_isPressed;
        m_isPressed = false;

        // R10-11: the pending values of the cards before typing ends (their slots may close the tool)
        QPointer<PDFAppEditContentTextEditor> guard(editor);
        getContext()->commitPendingEdits();
        if (!isAlive() || !guard)
        {
            return true;
        }
        editor->endTyping();
        if (isAlive())
        {
            update();
            if (!isWorking)
            {
                getController()->activateSelectTool();
            }
            else
            {
                getController()->finishGesture();
            }
        }
        return true;
    }

    if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) && !editor->isTyping() && !editor->isNewTextPending())
    {
        // Contract 9, item 4 (decisions 17 - 19 of pe6_packages.md): Enter on a selected object edits it as Enter of the
        // tool Select does - the tool Select takes the key (the controller outlives this tool, which the switch ends);
        // with nothing selected a new text by the keyboard: a line in the middle of the visible part (zadani_gui.md 4.23)
        if (!getContext()->getSelection()->isEmpty())
        {
            // More objects: no new text and no edit (Enter of Select does nothing for them either)
            if (getContext()->getSelection()->getCount() != 1)
            {
                return false;
            }
            QPointer<PDFAppEditContentToolController> controller(getController());
            controller->activateSelectTool();
            return controller && controller->getActiveToolId() == QLatin1String(PDFAppEditContentToolIds::SELECT) && controller->keyPress(event);
        }
        if (PDFAppEditContentView* view = getContext()->getView())
        {
            editor->startNewText(view->mapToScene(view->viewport()->rect().center()), std::nullopt);
            if (isAlive())
            {
                update();
            }
            return true;
        }
    }
    return false;
}

std::vector<PDFAppToolKey> PDFAppEditContentTextTool::getPageKeys() const
{
    using K = PDFAppEditContentKeyboard;
    const int count = int(getContext()->getSelection()->getCount());
    PDFAppToolKeyGroup group;
    group.add(-1, count == 0 ? K::tr("Start a new text") : K::tr("Edit the object"), { QKeySequence(Qt::Key_Return), QKeySequence(Qt::Key_Enter) })
         .setAvailable(count <= 1, count <= 1 ? QString() : K::tr("Select one object"));
    return group.keys;
}

bool PDFAppEditContentTextTool::cancel()
{
    // R10-11: the pending values of the cards before typing ends
    m_isPressed = false;
    getContext()->commitPendingEdits();
    if (!isAlive())
    {
        return true;
    }
    if (PDFAppEditContentTextEditor* editor = getEditor())
    {
        editor->endTyping();
    }
    return false;
}

bool PDFAppEditContentTextTool::isDragActive() const
{
    return m_isPressed;
}

QString PDFAppEditContentTextTool::getStatusText() const
{
    const PDFAppEditContentTextEditor* editor = getEditor();
    if (editor && editor->isTyping())
    {
        return PDFAppEditContentTextEditTool::getTypingStatusText(editor);
    }
    return tr("Text: click to type a line, or drag to draw a block that wraps · Esc finishes");
}

QCursor PDFAppEditContentTextTool::getCursor(const QPointF& scenePoint) const
{
    Q_UNUSED(scenePoint);
    return QCursor(Qt::IBeamCursor);
}

QRectF PDFAppEditContentTextTool::getPreviewRectangle(qreal pixelSize) const
{
    QRectF rectangle = getDragRectangle();
    const PDFAppEditContentTextEditor* editor = getEditor();
    if (editor && editor->isNewTextPending())
    {
        const QPointF origin = editor->getNewTextOrigin();
        const qreal size = PDFAppEditContentTextEditor::NEW_TEXT_FONT_SIZE;
        rectangle = rectangle.united(QRectF(origin.x(), origin.y() - 0.2 * size, editor->getNewTextWidth().value_or(1.0), 1.2 * size));
    }
    if (rectangle.isNull())
    {
        return QRectF();
    }
    const qreal margin = 4.0 * pixelSize;
    return rectangle.adjusted(-margin, -margin, margin, margin);
}

void PDFAppEditContentTextTool::paint(QPainter* painter, const PDFAppEditContentToolPaintContext& paintContext) const
{
    Q_UNUSED(paintContext);
    PDFPainterStateGuard guard(painter);
    painter->setBrush(Qt::NoBrush);

    // The block being dragged (1.5 px of the accent, frame -text-new-box)
    const QRectF block = getDragRectangle();
    if (!block.isNull())
    {
        painter->setPen(PDFAppEditContentTextToolsHelper::getAccentPen(1.5));
        painter->drawRect(block);
    }

    // The pending new text: the caret at its first base line, the frame of its block
    const PDFAppEditContentTextEditor* editor = getEditor();
    if (editor && editor->isNewTextPending())
    {
        const QPointF origin = editor->getNewTextOrigin();
        const qreal size = PDFAppEditContentTextEditor::NEW_TEXT_FONT_SIZE;
        if (const std::optional<PDFReal> width = editor->getNewTextWidth())
        {
            painter->setPen(PDFAppEditContentTextToolsHelper::getAccentPen(1.5));
            painter->drawRect(QRectF(origin.x(), origin.y() - 0.2 * size, *width, 1.2 * size));
        }
        painter->setPen(PDFAppEditContentTextToolsHelper::getAccentPen(1.5));
        painter->drawLine(QPointF(origin.x(), origin.y() - 0.2 * size), QPointF(origin.x(), origin.y() + 0.8 * size));
    }
}

PDFAppToolCommandState PDFAppEditContentTextTool::getApplicationCommandState(const QString& commandId) const
{
    const PDFAppEditContentTextEditor* editor = getEditor();
    return editor ? editor->getCommandState(commandId) : PDFAppToolCommandState::NotHandled;
}

void PDFAppEditContentTextTool::handleApplicationCommand(const QString& commandId)
{
    if (PDFAppEditContentTextEditor* editor = getEditor())
    {
        editor->handleCommand(commandId);
    }
}

// ---------------------------------------------------------------- entries

/// The tool Text of the toolbar (T)
class PDFAppEditContentTextToolEntry : public PDFAppEditContentDescribedToolEntry
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentTextToolEntry)

public:
    PDFAppEditContentTextToolEntry() :
        PDFAppEditContentDescribedToolEntry({ .id = PDFAppEditContentToolIds::TEXT, .place = Place::Toolbar, .order = 200,
                                              .translate = &PDFAppEditContentTextToolEntry::tr,
                                              .title = QT_TR_NOOP("Text"),
                                              .description = QT_TR_NOOP("Click to type a line, drag to draw a block that wraps"),
                                              .iconName = "text-label", .key = QKeySequence(Qt::Key_T) })
    {
    }

    virtual std::unique_ptr<PDFAppEditContentTool> createTool(PDFAppEditContentContext* context) const override { return std::make_unique<PDFAppEditContentTextTool>(context); }
};

/// Typing (a mode): the editor of a text object
class PDFAppEditContentTextEditToolEntry : public PDFAppEditContentDescribedToolEntry
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentTextEditToolEntry)

public:
    PDFAppEditContentTextEditToolEntry() :
        PDFAppEditContentDescribedToolEntry({ .id = PDFAppEditContentToolIds::TEXT_EDIT, .place = Place::Mode, .order = 200,
                                              .translate = &PDFAppEditContentTextEditToolEntry::tr,
                                              .title = QT_TR_NOOP("Typing") })
    {
    }

    virtual bool isEditorOf(const PDFContentNode& node, const PDFContentContainer& container) const override
    {
        Q_UNUSED(container);
        return node.getKind() == PDFContentNodeKind::TextObject;
    }
    virtual std::unique_ptr<PDFAppEditContentTool> createTool(PDFAppEditContentContext* context) const override { return std::make_unique<PDFAppEditContentTextEditTool>(context); }
};

/// Convert to Paths (the context menu; frame -text-to-paths): every selected text becomes a group of the paths of its glyphs
class PDFAppEditContentConvertToPathsEntry : public PDFAppEditContentDescribedActionEntry
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentConvertToPathsEntry)

public:
    using D = PDFAppEditContentActionDescriptor;

    static constexpr const char* NOTICE_CONVERTED = "text-converted";

    PDFAppEditContentConvertToPathsEntry() :
        PDFAppEditContentDescribedActionEntry({ .id = PDFAppEditContentActionIds::CONVERT_TO_PATHS, .translate = &PDFAppEditContentConvertToPathsEntry::tr,
                                                .title = QT_TR_NOOP("Convert to Paths"), .iconName = "text-to-path",
                                                .placements = { D::placement(PDFAppEditContentMenuIds::CONTEXT,
                                                                             PDFAppEditContentMenuIds::GROUP_CONVERT, 100) } })
    {
    }

    virtual bool isVisible(const PDFAppEditContentContext* context) const override { return PDFAppEditContentTextToolsHelper::hasSelectedText(context); }

    virtual bool isEnabled(const PDFAppEditContentContext* context) const override
    {
        return context->isEditingAllowed() && !PDFAppEditContentTextToolsHelper::getSelectedTexts(context).empty();
    }

    virtual void trigger(PDFAppEditContentContext* context) const override
    {
        const std::vector<PDFContentNodeReference> texts = PDFAppEditContentTextToolsHelper::getSelectedTexts(context);
        const PDFContentContainerPointer container = context->getContainer();
        if (texts.empty() || !container)
        {
            return;
        }

        const QByteArray tag = PDFAppEditContentTextToolsHelper::getTag(*container, texts.front().node);
        QPointer<PDFAppEditContentContext> guard(context);
        if (!context->execute(PDFContentTextCommands::createConvertTextToPaths(texts)) || !guard)
        {
            return;
        }

        // The notice of the frame (-text-to-paths); the sentence of the tag only for a tagged text
        PDFAppEditContentNoticeRequest request;
        request.id = QString::fromLatin1(NOTICE_CONVERTED);
        request.kind = PDFAppEditContentNoticeRequest::Kind::Event;
        request.title = tr("Text converted to paths");
        request.text = tag.isEmpty() ? tr("The outlines look the same but are no longer text: they cannot be searched, copied or typed in. Undo restores the text.")
                                     : tr("The outlines look the same but are no longer text: they cannot be searched, copied or typed in. The tag %1 keeps the words as Actual text. Undo restores the text.").arg(QString::fromLatin1(tag));
        context->showNotice(request);
    }
};

/// Merge Texts (QE.7): two or more selected texts of one parent become one text object
class PDFAppEditContentMergeTextsEntry : public PDFAppEditContentDescribedActionEntry
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentMergeTextsEntry)

public:
    using D = PDFAppEditContentActionDescriptor;

    PDFAppEditContentMergeTextsEntry() :
        PDFAppEditContentDescribedActionEntry({ .id = PDFAppEditContentActionIds::MERGE_TEXTS, .translate = &PDFAppEditContentMergeTextsEntry::tr,
                                                .title = QT_TR_NOOP("Merge Texts"), .iconName = "text-box",
                                                .placements = { D::placement(PDFAppEditContentMenuIds::CONTEXT,
                                                                             PDFAppEditContentMenuIds::GROUP_CONVERT, 200) } })
    {
    }

    virtual bool isVisible(const PDFAppEditContentContext* context) const override { return PDFAppEditContentTextToolsHelper::getSelectedTexts(context).size() >= 2; }

    virtual bool isEnabled(const PDFAppEditContentContext* context) const override
    {
        // Texts of one parent only (the command refuses the others)
        const std::vector<PDFContentNodeReference> texts = PDFAppEditContentTextToolsHelper::getSelectedTexts(context);
        const PDFContentContainerPointer container = context->getContainer();
        if (!context->isEditingAllowed() || texts.size() < 2 || !container)
        {
            return false;
        }
        const PDFContentNodePointer parent = container->getParent(texts.front().node);
        for (const PDFContentNodeReference& text : texts)
        {
            if (container->getParent(text.node) != parent)
            {
                return false;
            }
        }
        return true;
    }

    virtual void trigger(PDFAppEditContentContext* context) const override
    {
        const std::vector<PDFContentNodeReference> texts = PDFAppEditContentTextToolsHelper::getSelectedTexts(context);
        if (texts.size() >= 2)
        {
            context->execute(PDFContentTextCommands::createMergeTexts(texts));
        }
    }
};

/// Split Text (QE.7): while typing, the text behind the caret becomes a new text object
class PDFAppEditContentSplitTextEntry : public PDFAppEditContentDescribedActionEntry
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentSplitTextEntry)

public:
    using D = PDFAppEditContentActionDescriptor;

    PDFAppEditContentSplitTextEntry() :
        PDFAppEditContentDescribedActionEntry({ .id = PDFAppEditContentActionIds::SPLIT_TEXT, .translate = &PDFAppEditContentSplitTextEntry::tr,
                                                .title = QT_TR_NOOP("Split Text at the Caret"), .iconName = "text-cursor",
                                                .placements = { D::placement(PDFAppEditContentMenuIds::CONTEXT,
                                                                             PDFAppEditContentMenuIds::GROUP_CONVERT, 300) } })
    {
    }

    virtual bool isVisible(const PDFAppEditContentContext* context) const override
    {
        const PDFAppEditContentTextEditor* editor = PDFAppEditContentTextEditor::get(context);
        return editor && editor->isTyping();
    }

    virtual bool isEnabled(const PDFAppEditContentContext* context) const override
    {
        const PDFAppEditContentTextEditor* editor = PDFAppEditContentTextEditor::get(context);
        return context->isEditingAllowed() && editor && editor->isTyping() && editor->getCaret() > 0 && editor->getCaret() < editor->getModel().getItemCount() &&
               context->isNodeChangeable(editor->getTextNode());
    }

    virtual void trigger(PDFAppEditContentContext* context) const override
    {
        PDFAppEditContentTextEditor* editor = PDFAppEditContentTextEditor::get(context);
        if (!editor || !editor->isTyping())
        {
            return;
        }
        const PDFContentNodeReference text = editor->getTextNode();
        const size_t position = editor->getCaret();
        // Typing ends (the tool returns to Select), then the text is split
        QPointer<PDFAppEditContentContext> guard(context);
        context->getToolController()->activateSelectTool();
        if (guard && editor->isTyping())
        {
            editor->endTyping();
        }
        if (guard)
        {
            context->execute(PDFContentTextCommands::createSplitText(text, position));
        }
    }
};

void PDFAppEditContentTextTools::registerParts(PDFAppEditContentRegistry* registry)
{
    registry->addTool(std::make_unique<PDFAppEditContentTextToolEntry>());
    registry->addTool(std::make_unique<PDFAppEditContentTextEditToolEntry>());
    registry->addAction(std::make_unique<PDFAppEditContentConvertToPathsEntry>());
    registry->addAction(std::make_unique<PDFAppEditContentMergeTextsEntry>());
    registry->addAction(std::make_unique<PDFAppEditContentSplitTextEntry>());
}

}   // namespace pdf
