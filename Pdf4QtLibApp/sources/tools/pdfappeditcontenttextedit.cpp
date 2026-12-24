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

// Edit Content, stage E2, package P22 (text on the canvas): typing in a text - the controller of typing (the service
// TEXT_EDITOR) and the one permanent typing item (zadani_gui.md 4.17).

#include "pdfappeditcontenttextedit.h"

#include "pdfappcommand.h"
#include "pdfappcontext.h"
#include "pdfappeditcontentcards.h"
#include "pdfappeditcontentcards_text.h"
#include "pdfappeditcontentclipboard.h"
#include "pdfappeditcontentcontext.h"
#include "pdfappeditcontentregistry.h"
#include "pdfappeditcontentscene.h"
#include "pdfappeditcontentselection.h"
#include "pdfappeditcontenttools.h"
#include "pdfappeditcontentview.h"
#include "pdfdocumenttoolgui.h"
#include "pdfshortcutrepository.h"

#include "pdfcontenteditsession.h"
#include "pdfcontentfonts.h"
#include "pdfcontentundostack.h"
#include "pdfpainterutils.h"
#include "pdfthemefonts.h"
#include "pdfthememanager.h"

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QFontMetricsF>
#include <QGraphicsPolygonItem>
#include <QGuiApplication>
#include <QInputMethod>
#include <QInputMethodEvent>
#include <QInputMethodQueryEvent>
#include <QKeyEvent>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPen>
#include <QStyleHints>

#include <algorithm>
#include <cmath>
#include <iterator>
#include <set>

namespace pdf
{

/// Helpers of the typing of this file
class PDFAppEditContentTextEditHelper
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentTextEditHelper)

public:
    PDFAppEditContentTextEditHelper() = delete;

    /// The property of a row of the menu of typing, which triggers an action entry (its identifier) instead of a routed
    /// command of the application (the data of the other rows)
    static constexpr const char* MENU_ACTION_PROPERTY = "editContentActionId";

    static QColor getThemeColor(PDFThemeColors::Color color)
    {
        return PDFThemeManager::getInstance()->getColor(color);
    }

    /// A key, which types its text (zadani_gui.md 4.17): a printable text without Ctrl, Alt or Meta, AltGr (Ctrl + Alt)
    /// with a printable text allowed
    static bool isTextKey(const QKeyEvent* event)
    {
        const QString text = event->text();
        if (text.isEmpty())
        {
            return false;
        }
        const Qt::KeyboardModifiers modifiers = event->modifiers();
        const bool isControl = modifiers.testFlag(Qt::ControlModifier);
        const bool isAlt = modifiers.testFlag(Qt::AltModifier);
        if (modifiers.testFlag(Qt::MetaModifier) || isControl != isAlt)
        {
            return false;
        }
        return isPrintable(text);
    }

    /// Every character of the text can be typed (no control character, no refused character of the core)
    static bool isPrintable(const QString& text)
    {
        for (const char32_t codePoint : text.toUcs4())
        {
            if (codePoint < 0x20 || codePoint == 0x7F || PDFContentTextModel::isRefusedCharacter(codePoint))
            {
                return false;
            }
        }
        return !text.isEmpty();
    }

    /// A position is the start of a line other than the first one (the end of the line before it too)
    static bool isLineBoundary(const PDFContentTextModel& model, size_t position)
    {
        const std::vector<PDFContentTextLine>& lines = model.getLines();
        for (size_t i = 1; i < lines.size(); ++i)
        {
            if (lines[i].firstItem == position)
            {
                return true;
            }
        }
        return false;
    }

    /// The line of the caret (a boundary drawn at the start of the next line belongs to that line)
    static size_t getCaretLineIndex(const PDFContentTextModel& model, size_t position, bool isLineStart)
    {
        const std::vector<PDFContentTextLine>& lines = model.getLines();
        if (isLineStart)
        {
            for (size_t i = 1; i < lines.size(); ++i)
            {
                if (lines[i].firstItem == position)
                {
                    return i;
                }
            }
        }
        return model.getLineOfPosition(position);
    }

    /// The number of code points of a text, which are items (a line break is none)
    static size_t getItemCodePoints(const QString& text)
    {
        size_t count = 0;
        for (const char32_t codePoint : text.toUcs4())
        {
            if (codePoint != U'\n' && codePoint != U'\r' && codePoint != 0x2028)
            {
                ++count;
            }
        }
        return count;
    }

    /// The name of the font at a place of the text (the card, the notices); "the font" without one
    static QString getFontName(const PDFContentTextModel& model, size_t first, size_t count)
    {
        const PDFContentTextRangeState state = model.getRangeState(first, count);
        if (state.fontName && !state.fontName->isEmpty())
        {
            return *state.fontName;
        }
        return tr("the font");
    }

    /// A label of the canvas (frames -text-no-unicode, -text-fallback, -text-missing-glyph: Inter Medium 10, padding 2 / 5,
    /// radius 4) drawn in the pixels of the device with its bottom center at \p anchor
    static void drawLabel(QPainter* painter, const QPointF& anchor, const QString& text, PDFThemeColors::Color background, std::optional<PDFThemeColors::Color> border, PDFThemeColors::Color foreground)
    {
        PDFPainterStateGuard guard(painter);
        painter->setWorldTransform(QTransform());
        const QFont font = PDFThemeFonts::getFont(QFont::Medium, 10);
        const QFontMetricsF metrics(font);
        const QSizeF size(metrics.horizontalAdvance(text) + 10.0, metrics.height() + 4.0);
        const QRectF rectangle(anchor.x() - size.width() / 2.0, anchor.y() - size.height(), size.width(), size.height());
        painter->setPen(border ? QPen(getThemeColor(*border), 1.0) : QPen(Qt::NoPen));
        painter->setBrush(getThemeColor(background));
        painter->drawRoundedRect(rectangle, 4.0, 4.0);
        painter->setPen(getThemeColor(foreground));
        painter->setFont(font);
        painter->drawText(rectangle, Qt::AlignCenter, text);
    }

    /// The cosmetic pen of the accent color
    static QPen getAccentPen(qreal width)
    {
        QPen pen(getThemeColor(PDFThemeColors::BgAccent));
        pen.setCosmetic(true);
        pen.setWidthF(width);
        return pen;
    }

    /// R10-4: the sorted union of the glyphs of the model without a font and of the typed ones (one pass over the items,
    /// once per change of the model - never per paint)
    static std::vector<size_t> getWithoutFontMarks(const PDFContentTextModel& model, const std::vector<size_t>& typed)
    {
        std::vector<size_t> marks;
        const std::vector<PDFContentTextModelItem>& items = model.getItems();
        for (size_t i = 0; i < items.size(); ++i)
        {
            if (items[i].isWithoutFont)
            {
                marks.push_back(i);
            }
        }
        if (!typed.empty())
        {
            std::vector<size_t> merged;
            merged.reserve(marks.size() + typed.size());
            std::set_union(marks.cbegin(), marks.cend(), typed.cbegin(), typed.cend(), std::back_inserter(merged));
            marks = std::move(merged);
        }
        return marks;
    }

    /// Two items are the same content (R10-7): the kind, the code, the Unicode value, the width and the advance
    static bool isSameItem(const PDFContentTextModelItem& first, const PDFContentTextModelItem& second)
    {
        return first.kind == second.kind && first.codeBytes == second.codeBytes && first.text == second.text && first.isWithoutFont == second.isWithoutFont &&
               std::abs(first.adjustment - second.adjustment) <= 1e-9 && std::abs(first.advance - second.advance) <= 1e-9;
    }

    /// R10-7: the end of the changed range in the new model - the items after the common prefix and before the common
    /// suffix of the two models changed (one linear pass); the end of the common prefix when nothing changed
    static size_t getChangedRangeEnd(const PDFContentTextModel& before, const PDFContentTextModel& after)
    {
        const std::vector<PDFContentTextModelItem>& oldItems = before.getItems();
        const std::vector<PDFContentTextModelItem>& newItems = after.getItems();
        const size_t limit = std::min(oldItems.size(), newItems.size());
        size_t prefix = 0;
        while (prefix < limit && isSameItem(oldItems[prefix], newItems[prefix]))
        {
            ++prefix;
        }
        size_t suffix = 0;
        while (suffix < limit - prefix && isSameItem(oldItems[oldItems.size() - 1 - suffix], newItems[newItems.size() - 1 - suffix]))
        {
            ++suffix;
        }
        return newItems.size() - suffix;
    }

    /// R10-8: what the assistive technologies are told of the caret - the count of the selected characters, else the
    /// character at the caret
    static QString getCaretAnnouncement(const PDFContentTextModel& model, size_t caret, size_t anchor)
    {
        const std::vector<PDFContentTextModelItem>& items = model.getItems();
        if (caret != anchor)
        {
            // R13-6: counted as the card Selection and the status count them
            const size_t first = std::min(caret, anchor);
            const size_t last = std::min(std::max(caret, anchor), items.size());
            return tr("%Ln character(s) selected", nullptr, PDFAppEditContentTextEditor::getCharacterCount(model, first, last > first ? last - first : 0));
        }
        if (caret >= items.size())
        {
            return tr("End of the text");
        }
        const PDFContentTextModelItem& item = items[caret];
        if (!item.isGlyph() || item.isWordSpace)
        {
            return tr("Space");
        }
        if (item.text.isEmpty())
        {
            return tr("Glyph %1 without a Unicode value").arg(item.cid);
        }
        return item.text;
    }

    /// The properties set in \p source replace those of \p target (the pending properties of the next character); the
    /// leading only with \p isWithLeading (a new text: the line spacing of its lines)
    static void mergeProperties(PDFContentTextProperties* target, const PDFContentTextProperties& source, bool isWithLeading)
    {
        if (source.fontSize) { target->fontSize = source.fontSize; }
        if (source.characterSpacing) { target->characterSpacing = source.characterSpacing; }
        if (source.wordSpacing) { target->wordSpacing = source.wordSpacing; }
        if (source.horizontalScaling) { target->horizontalScaling = source.horizontalScaling; }
        if (source.rise) { target->rise = source.rise; }
        if (source.renderingMode) { target->renderingMode = source.renderingMode; }
        if (source.fillColor) { target->fillColor = source.fillColor; }
        if (source.strokeColor) { target->strokeColor = source.strokeColor; }
        if (source.font) { target->font = source.font; }
        if (source.leading && isWithLeading) { target->leading = source.leading; }
    }

    /// A remembered step of the undo stack, which the stack has dropped (its first command is gone)
    template<typename Step>
    static bool isExpiredStep(const Step& step)
    {
        return step.command.expired();
    }

    /// Every selected node is inside of the text (a descendant; bounded by the depth of the tree for each node, the nodes
    /// by the selection - a command selects the few shows it changed)
    static bool isSelectionInside(const PDFAppEditContentContext* context, const PDFContentNodeReference& text)
    {
        const PDFAppEditContentSelection* selection = context ? context->getSelection() : nullptr;
        const PDFContentContainerPointer container = context ? context->getSession()->getContainer(text.container) : PDFContentContainerPointer();
        if (!selection || selection->isEmpty() || !container)
        {
            return false;
        }
        for (const PDFContentNodeReference& node : selection->getNodes())
        {
            bool isInside = false;
            PDFContentNodePointer parent = node.container == text.container ? container->getParent(node.node) : PDFContentNodePointer();
            for (int depth = 0; parent && !isInside && depth <= PDFContentContainer::MAXIMUM_DEPTH; ++depth)
            {
                isInside = parent->getId() == text.node;
                parent = container->getParent(parent->getId());
            }
            if (!isInside)
            {
                return false;
            }
        }
        return true;
    }

    /// The selection of objects is exactly the typed text
    static bool isSelectionOf(const PDFAppEditContentContext* context, const PDFContentNodeReference& text)
    {
        const PDFAppEditContentSelection* selection = context ? context->getSelection() : nullptr;
        return selection && selection->getCount() == 1 && selection->getNodes().front() == text;
    }
};

// ---------------------------------------------------------------- PDFAppEditContentTextEditor

PDFAppEditContentTextEditor::PDFAppEditContentTextEditor(PDFAppEditContentContext* context, QObject* parent) :
    BaseClass(parent),
    PDFRetirable(this),
    m_context(context)
{
    // The blink of the caret (R10 item 18): a member, a child of this object; it runs only while typing
    m_caretTimer.setParent(this);
    m_caretTimer.setObjectName(QStringLiteral("editContentCaretTimer"));
    connect(&m_caretTimer, &QTimer::timeout, this, &PDFAppEditContentTextEditor::onCaretTimer);

    if (context)
    {
        PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::sessionReplaced, this, &PDFAppEditContentTextEditor::onSessionReplaced);
        PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::pageChanged, this, &PDFAppEditContentTextEditor::onPageChanged);
        PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::editingAboutToStop, this, &PDFAppEditContentTextEditor::onEditingAboutToStop);
        if (PDFAppEditContentSelection* selection = context->getSelection())
        {
            PDFDeferredDeletion::connect(selection, &PDFAppEditContentSelection::changed, this, &PDFAppEditContentTextEditor::onSelectionChanged);
        }
        connectSession();
    }
}

// The menu is owned (setOwner): the retire of this object retires it, a delete without a retire deletes it later
PDFAppEditContentTextEditor::~PDFAppEditContentTextEditor() = default;

PDFAppEditContentContext* PDFAppEditContentTextEditor::getContext() const
{
    return m_context.data();
}

PDFAppEditContentTextEditor* PDFAppEditContentTextEditor::get(const PDFAppEditContentContext* context)
{
    return context ? qobject_cast<PDFAppEditContentTextEditor*>(context->getService(QString::fromLatin1(PDFAppEditContentServiceIds::TEXT_EDITOR))) : nullptr;
}

void PDFAppEditContentTextEditor::connectSession()
{
    if (PDFContentEditSession* session = m_context ? m_context->getSession() : nullptr)
    {
        PDFDeferredDeletion::connect(session, &PDFContentEditSession::modelChanged, this, &PDFAppEditContentTextEditor::onModelChanged);
        PDFDeferredDeletion::connect(session, &PDFContentEditSession::editorStateChanged, this, &PDFAppEditContentTextEditor::onEditorStateChanged);
    }
}

PDFAppEditContentScene* PDFAppEditContentTextEditor::getScene()
{
    PDFAppEditContentScene* scene = m_context ? m_context->getScene() : nullptr;
    if (scene && scene != m_scene && !PDFDeferredDeletion::isRetired(scene))
    {
        // A new scene (a canvas is created once per entry of the tool): its end of typing and its own end
        if (m_scene)
        {
            QObject::disconnect(m_sceneNotifierConnection);
        }
        m_scene = scene;
        PDFDeferredDeletion::connect(scene, &PDFAppEditContentScene::typingEnded, this, &PDFAppEditContentTextEditor::onTypingEnded);
        m_sceneNotifierConnection = PDFDeferredDeletion::connect(PDFDeferredDeletion::getNotifier(scene), &PDFLifetimeNotifier::aboutToBeDeleted, this, &PDFAppEditContentTextEditor::onSceneAboutToBeDeleted);
    }
    return scene && !PDFDeferredDeletion::isRetired(scene) ? scene : nullptr;
}

std::pair<size_t, size_t> PDFAppEditContentTextEditor::getSelection() const
{
    const size_t first = std::min(m_caret, m_anchor);
    const size_t last = std::max(m_caret, m_anchor);
    return std::make_pair(first, last - first);
}

QString PDFAppEditContentTextEditor::getSelectedText() const
{
    const auto [first, count] = getSelection();
    return count > 0 ? m_model.getText(first, count) : QString();
}

QTransform PDFAppEditContentTextEditor::getTextMatrix() const
{
    QTransform containerToPage;
    if (m_context && m_node.isValid())
    {
        containerToPage = PDFAppEditContentGeometryHelper::getContainerToPageMatrix(*m_context->getSession(), m_node.container, m_context->getIsolationPath()).value_or(QTransform());
    }
    return m_model.getMatrix() * containerToPage;
}

QLineF PDFAppEditContentTextEditor::getCaretLine() const
{
    if (!isTyping())
    {
        return QLineF();
    }
    return getTextMatrix().map(m_model.getCaretLine(m_caret, m_isCaretAtLineStart));
}

std::optional<size_t> PDFAppEditContentTextEditor::getSelectedGlyphWithoutUnicode() const
{
    const auto [first, count] = getSelection();
    if (count != 1 || first >= m_model.getItemCount())
    {
        return std::nullopt;
    }
    const PDFContentTextModelItem& item = m_model.getItems()[first];
    if (item.isGlyph() && item.text.isEmpty() && !item.isWithoutFont)
    {
        return first;
    }
    return std::nullopt;
}

bool PDFAppEditContentTextEditor::isFallbackItem(size_t item) const
{
    // R10-4: one binary search (the marks are sorted)
    return std::binary_search(m_fallbackItems.cbegin(), m_fallbackItems.cend(), item);
}

bool PDFAppEditContentTextEditor::isWithoutFontItem(size_t item) const
{
    if (item < m_model.getItemCount() && m_model.getItems()[item].isWithoutFont)
    {
        return true;
    }
    return std::binary_search(m_withoutFontMarks.cbegin(), m_withoutFontMarks.cend(), item);
}

bool PDFAppEditContentTextEditor::beginTyping(const PDFContentNodeReference& text, std::optional<QPointF> scenePoint)
{
    QPointer<PDFAppEditContentTextEditor> guard(this);
    PDFAppEditContentContext* context = m_context.data();
    PDFAppEditContentScene* scene = getScene();
    if (!context || !scene || PDFDeferredDeletion::isRetired(this) || !context->isEditingAllowed())
    {
        return false;
    }

    const PDFContentContainerPointer container = context->getContainer();
    const PDFContentNodePointer node = container && container->getKey() == text.container ? container->getNode(text.node) : PDFContentNodePointer();
    if (!node || node->getKind() != PDFContentNodeKind::TextObject || !context->isNodeChangeable(text))
    {
        return false;
    }

    PDFContentTextModel model = PDFContentTextCommands::getModel(context->getSession(), text);
    if (model.getEditability() != PDFContentTextEditability::Editable)
    {
        // Typing disabled (zadani_gui.md 4.17): the double click only selects, the notice says why
        if (context->getSelection()->getNodes() != std::vector<PDFContentNodeReference>{ text })
        {
            context->getSelection()->setNode(text);
        }
        if (!guard || PDFDeferredDeletion::isRetired(this))
        {
            return false;
        }

        PDFAppEditContentNoticeRequest request;
        request.id = QString::fromLatin1(NOTICE_NOT_EDITABLE);
        request.kind = PDFAppEditContentNoticeRequest::Kind::Event;
        request.severity = PDFAppEditContentNoticeRequest::Severity::Information;
        request.title = tr("This text cannot be typed in");
        request.text = PDFContentTextModel::getEditabilityText(model.getEditability());
        if (request.text.isEmpty())
        {
            request.text = tr("Its glyphs cannot be edited here. The text can still be moved, deleted, reordered and colored as a whole.");
        }
        context->showNotice(request);
        return false;
    }

    // The pending new text ends (its card goes: foreign code); the text is the selection (the tree and the cards show it)
    cancelNewText();
    if (!guard || PDFDeferredDeletion::isRetired(this) || !m_context)
    {
        return false;
    }
    if (context->getSelection()->getNodes() != std::vector<PDFContentNodeReference>{ text })
    {
        context->getSelection()->setNode(text);
        if (!guard || PDFDeferredDeletion::isRetired(this) || !m_context)
        {
            return false;
        }
    }

    m_node = text;
    m_removedNode = PDFContentNodeReference();
    m_model = std::move(model);
    m_preedit.clear();
    m_preeditCursor = 0;
    m_pendingProperties = PDFContentTextProperties();
    m_fallbackItems.clear();
    m_withoutFontItems.clear();
    m_withoutFontMarks = PDFAppEditContentTextEditHelper::getWithoutFontMarks(m_model, m_withoutFontItems);
    m_isCaretAtLineStart = false;
    m_caret = m_model.getItemCount();
    if (scenePoint)
    {
        bool isInvertible = false;
        const QTransform inverse = getTextMatrix().inverted(&isInvertible);
        if (isInvertible)
        {
            m_caret = std::min(m_model.hitTest(inverse.map(*scenePoint)), m_model.getItemCount());
            m_isCaretAtLineStart = PDFAppEditContentTextEditHelper::isLineBoundary(m_model, m_caret);
        }
    }
    m_anchor = m_caret;

    // The scene: the item of the text hidden, the typing item shown with the focus (it reads the state set above). An
    // earlier typing of another text ends first (typingEnded of that text: onTypingEnded ignores it, the node differs).
    scene = getScene();
    if (!scene || !scene->beginTyping(text))
    {
        if (guard)
        {
            clearState();
        }
        return false;
    }
    if (!guard || PDFDeferredDeletion::isRetired(this))
    {
        return false;
    }

    // R10-2: the keys go to the typing item of the view also when typing starts from the tree (Enter, a double click
    // of a row) or from a card - the focus of the scene alone leaves the keys with the widget, which had the focus
    if (PDFAppEditContentView* view = m_context ? m_context->getView() : nullptr)
    {
        if (view->isVisible() && !view->hasFocus() && !PDFDeferredDeletion::isRetired(view))
        {
            view->setFocus(Qt::OtherFocusReason);
            if (!guard || PDFDeferredDeletion::isRetired(this) || !isTyping())
            {
                return false;
            }
        }
    }

    installViewFilter();
    restartCaretBlink();
    updateGlyphCard();
    notifyChanged();
    return guard && isTyping();
}

void PDFAppEditContentTextEditor::endTyping()
{
    // The pending new text ends (its card goes: foreign code)
    QPointer<PDFAppEditContentTextEditor> guard(this);
    cancelNewText();
    if (!guard || PDFDeferredDeletion::isRetired(this) || !isTyping() || m_isEnding)
    {
        return;
    }

    m_isEnding = true;
    PDFAppEditContentScene* scene = getScene();
    if (scene && scene->isTyping() && scene->getTypingNode() == m_node)
    {
        // typingEnded reaches onTypingEnded, which clears the state
        scene->endTyping();
    }
    if (guard)
    {
        m_isEnding = false;
        if (isTyping())
        {
            deleteIfEmpty();
            clearState();
            closeMenu();
            updateGlyphCard();
            notifyChanged();
        }
    }
}

void PDFAppEditContentTextEditor::closeMenu()
{
    // R10-14: a row of the menu of typing would act on the objects once typing ended (the active tool is Select then)
    if (QMenu* menu = m_menu.data())
    {
        m_menu = nullptr;
        menu->close();
        PDFDeferredDeletion::retire(menu);
    }
}

void PDFAppEditContentTextEditor::deleteIfEmpty()
{
    // A text emptied by typing stays in the page while typing lasts (the core keeps a marker, so typing can go on there);
    // at the end of typing it is deleted - from the event loop (typing may end inside of a change of the model), its own
    // undo step (a delete does not merge with the typing)
    PDFAppEditContentContext* context = m_context.data();
    if (!context || !m_node.isValid() || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }
    const PDFContentTextModel model = PDFContentTextCommands::getModel(context->getSession(), m_node);
    if (model.isValid() && model.getGlyphCount() == 0 && context->isNodeChangeable(m_node))
    {
        context->requestExecute(PDFContentCommandFactory::createDelete({ m_node }));
    }
}

void PDFAppEditContentTextEditor::clearState()
{
    m_node = PDFContentNodeReference();
    m_model = PDFContentTextModel();
    m_caret = 0;
    m_anchor = 0;
    m_isCaretAtLineStart = false;
    m_preedit.clear();
    m_preeditCursor = 0;
    m_pendingProperties = PDFContentTextProperties();
    m_fallbackItems.clear();
    m_withoutFontItems.clear();
    m_withoutFontMarks.clear();
    m_caretTimer.stop();
    m_isCaretVisible = true;
}

void PDFAppEditContentTextEditor::reloadModel()
{
    if (!m_context || !m_node.isValid())
    {
        return;
    }

    m_model = PDFContentTextCommands::getModel(m_context->getSession(), m_node);
    m_withoutFontMarks = PDFAppEditContentTextEditHelper::getWithoutFontMarks(m_model, m_withoutFontItems);
    const size_t count = m_model.getItemCount();
    m_caret = std::min(m_caret, count);
    m_anchor = std::min(m_anchor, count);
    if (m_isCaretAtLineStart && !PDFAppEditContentTextEditHelper::isLineBoundary(m_model, m_caret))
    {
        m_isCaretAtLineStart = false;
    }
}

void PDFAppEditContentTextEditor::notifyChanged()
{
    // The caret is solid for one period after a key, a move or a change (R10 item 18)
    restartCaretBlink();
    if (PDFAppEditContentScene* scene = m_scene.data())
    {
        if (!PDFDeferredDeletion::isRetired(scene))
        {
            if (PDFAppEditContentTextEditItem* item = dynamic_cast<PDFAppEditContentTextEditItem*>(scene->getTypingItem()))
            {
                item->refresh();
            }
        }
    }

    // R10-15: the status text and the commands of the window (Copy, Cut) follow the caret and the selected characters
    // (the update of the controller is coalesced: one per turn of the event loop); R10-8: the assistive technologies
    if (PDFAppEditContentToolController* controller = m_context && !PDFDeferredDeletion::isRetired(this) ? m_context->getToolController() : nullptr)
    {
        controller->requestStateUpdate();
    }
    announceState();
    Q_EMIT stateChanged();
}

void PDFAppEditContentTextEditor::announceState()
{
    PDFAppEditContentView* view = m_context && !PDFDeferredDeletion::isRetired(this) ? m_context->getView() : nullptr;
    if (!view || PDFDeferredDeletion::isRetired(view))
    {
        return;
    }

    // Contract 9, item 7: an input method and a magnifier follow the caret - the view (the focus object while typing)
    // is asked again for the rectangle of the caret and whether it takes the input method (QInputMethod emits
    // cursorRectangleChanged; no signal of this object)
    if (view->hasFocus())
    {
        QGuiApplication::inputMethod()->update(Qt::ImEnabled | Qt::ImCursorRectangle | Qt::ImAnchorRectangle);
    }

    // The start of typing tells the mode and the character at the caret, its end the selection of objects again (an empty
    // request); while typing a move of the caret or of the anchor tells the character or the count of the selected ones
    const bool isTypingNow = isTyping();
    if (isTypingNow != m_wasAnnouncedTyping)
    {
        m_wasAnnouncedTyping = isTypingNow;
        m_announcedCaret = m_caret;
        m_announcedAnchor = m_anchor;
        view->announce(isTypingNow ? tr("Typing in the text · %1").arg(PDFAppEditContentTextEditHelper::getCaretAnnouncement(m_model, m_caret, m_anchor)) : QString());
        return;
    }
    if (isTypingNow && (m_caret != m_announcedCaret || m_anchor != m_announcedAnchor))
    {
        m_announcedCaret = m_caret;
        m_announcedAnchor = m_anchor;
        view->announce(PDFAppEditContentTextEditHelper::getCaretAnnouncement(m_model, m_caret, m_anchor));
    }
}

void PDFAppEditContentTextEditor::restartCaretBlink()
{
    // QStyleHints::cursorFlashTime: the whole period of the blink (0 = no blinking); the first change after a solid period
    const int flashTime = QGuiApplication::styleHints() ? QGuiApplication::styleHints()->cursorFlashTime() : 0;
    m_isCaretVisible = true;
    if (!isTyping() || flashTime <= 0 || PDFDeferredDeletion::isRetired(this))
    {
        m_caretTimer.stop();
        return;
    }
    m_caretTimer.start(flashTime);
}

void PDFAppEditContentTextEditor::onCaretTimer()
{
    const int flashTime = QGuiApplication::styleHints() ? QGuiApplication::styleHints()->cursorFlashTime() : 0;
    if (!isTyping() || flashTime <= 0 || PDFDeferredDeletion::isRetired(this))
    {
        m_caretTimer.stop();
        m_isCaretVisible = true;
        return;
    }

    // Half of the period shown, half hidden; only the rectangle of the caret is painted again (no state of the model
    // changes) - the paint of the item draws only the glyphs, which meet it, so a long text costs nothing per blink
    m_isCaretVisible = !m_isCaretVisible;
    m_caretTimer.setInterval(std::max(1, flashTime / 2));
    if (PDFAppEditContentScene* scene = m_scene.data())
    {
        if (QGraphicsItem* item = !PDFDeferredDeletion::isRetired(scene) ? scene->getTypingItem() : nullptr)
        {
            const PDFAppEditContentTextEditItem* typingItem = dynamic_cast<const PDFAppEditContentTextEditItem*>(item);
            const QRectF caret = typingItem ? typingItem->getCaretRectangle() : QRectF();
            if (!caret.isNull())
            {
                // The caret is drawn 3 px longer at both ends and 2 px wide (cosmetic, antialiased)
                const qreal margin = 4.0 * scene->getPixelSize();
                item->update(caret.adjusted(-margin, -margin, margin, margin));
            }
            else
            {
                item->update();
            }
        }
    }
}

void PDFAppEditContentTextEditor::updateGlyphCard()
{
    if (PDFAppEditContentContext* context = m_context.data())
    {
        const QString cardId = QString::fromLatin1(PDFAppEditContentCardIds::GLYPH);
        const bool isRequested = getSelectedGlyphWithoutUnicode().has_value();
        if (context->isCardRequested(cardId) != isRequested)
        {
            // The notice of the frame -text-no-unicode comes with the card and goes with it
            if (isRequested)
            {
                PDFAppEditContentNoticeRequest request;
                request.id = QString::fromLatin1(NOTICE_NO_UNICODE);
                request.kind = PDFAppEditContentNoticeRequest::Kind::Event;
                request.severity = PDFAppEditContentNoticeRequest::Severity::Information;
                request.title = tr("Glyph without a Unicode value");
                request.text = tr("It stays in the text as a drawing of its outline. It can be moved, deleted and duplicated inside this document; text search and copying as text skip it.");
                context->showNotice(request);
            }
            else
            {
                context->hideNotice(QString::fromLatin1(NOTICE_NO_UNICODE));
            }
            if (m_context)
            {
                m_context->setCardRequested(cardId, isRequested);
            }
        }
    }
}

bool PDFAppEditContentTextEditor::executeTextCommand(const PDFContentCommandPointer& command)
{
    PDFAppEditContentContext* context = m_context.data();
    if (!context || !command)
    {
        return false;
    }

    QPointer<PDFAppEditContentTextEditor> guard(this);
    m_isExecuting = true;
    const bool isApplied = context->execute(command);
    if (guard)
    {
        m_isExecuting = false;
    }
    return isApplied && guard && !PDFDeferredDeletion::isRetired(this);
}

bool PDFAppEditContentTextEditor::replace(size_t first, size_t count, const QString& text)
{
    PDFAppEditContentContext* context = m_context.data();
    if (!context || !isTyping() || !context->isNodeChangeable(m_node) || text.size() > PDFContentTextModel::MAXIMUM_TEXT_LENGTH)
    {
        return false;
    }

    QPointer<PDFAppEditContentTextEditor> guard(this);
    const PDFContentNodeReference node = m_node;
    const PDFContentTextWrapOptions wrapOptions = getWrap(node);
    const std::optional<PDFContentTextWrapOptions> wrap = wrapOptions.isEnabled ? std::make_optional(wrapOptions) : std::nullopt;
    const size_t oldCount = m_model.getItemCount();
    const bool isInActualText = m_model.getRangeState(first, std::max<size_t>(count, 1)).isInActualText;
    const std::vector<PDFContentTextEncoding> encodings = text.isEmpty() ? std::vector<PDFContentTextEncoding>() : PDFContentTextCommands::classifyText(context->getSession(), node, first, text);
    const PDFContentTextProperties properties = m_pendingProperties;
    const bool isWithProperties = !text.isEmpty() && !properties.isEmpty();

    if (isWithProperties)
    {
        context->beginMacro(tr("Typing"));
    }
    // A caret drawn at the start of a line (a position, which also ends the line before it) types into that line: a
    // character goes in front of its first item, Enter makes the empty line in front of it
    const bool isLineStart = count == 0 && first == m_caret && m_isCaretAtLineStart;
    bool isApplied = executeTextCommand(PDFContentTextCommands::createReplaceText(node, first, count, text, wrap, isLineStart));
    if (!guard || PDFDeferredDeletion::isRetired(this) || !m_context)
    {
        return false;
    }

    size_t inserted = 0;
    if (isApplied)
    {
        reloadModel();
        const size_t newCount = m_model.getItemCount();
        inserted = newCount + count >= oldCount ? newCount + count - oldCount : 0;
        m_caret = std::min(first + inserted, newCount);
        m_anchor = m_caret;
        m_isCaretAtLineStart = !text.isEmpty() && text.endsWith(QChar(u'\n')) && PDFAppEditContentTextEditHelper::isLineBoundary(m_model, m_caret);

        // Contract 6, rule 3b for the typed characters: a typed character went to a Type 3 font (the font of the place
        // lacks it and its fallback face is not embedded, or a run of a document Type 3 font) - the command would
        // refuse the rendering mode and the other properties with it, so the mode is left out for this command only
        PDFContentTextProperties typedProperties = properties;
        if (isWithProperties && inserted > 0 && m_model.getRangeState(first, inserted).hasType3)
        {
            typedProperties.renderingMode = std::nullopt;
        }
        if (isWithProperties && inserted > 0 && !typedProperties.isEmpty())
        {
            executeTextCommand(PDFContentTextCommands::createSetTextProperties(node, first, inserted, typedProperties));
            if (!guard || PDFDeferredDeletion::isRetired(this) || !m_context)
            {
                return false;
            }
            reloadModel();
        }
    }
    if (isWithProperties)
    {
        m_context->endMacro();
    }

    if (isApplied)
    {
        // The marks of the typed characters (a fallback font underlined, a glyph without a font boxed)
        m_fallbackItems.clear();
        m_withoutFontItems.clear();
        size_t position = first;
        const QList<uint> codePoints = text.toUcs4();
        for (qsizetype i = 0; i < codePoints.size(); ++i)
        {
            const char32_t codePoint = char32_t(codePoints[i]);
            if (codePoint == U'\n' || codePoint == U'\r' || codePoint == 0x2028)
            {
                continue;
            }
            if (size_t(i) < encodings.size() && position < first + inserted)
            {
                if (encodings[size_t(i)] == PDFContentTextEncoding::Fallback)
                {
                    m_fallbackItems.push_back(position);
                }
                else if (encodings[size_t(i)] == PDFContentTextEncoding::WithoutFont)
                {
                    m_withoutFontItems.push_back(position);
                }
            }
            ++position;
        }
        m_withoutFontMarks = PDFAppEditContentTextEditHelper::getWithoutFontMarks(m_model, m_withoutFontItems);
        showTypingNotices(encodings, text, first, isInActualText);
        if (!guard || PDFDeferredDeletion::isRetired(this))
        {
            return false;
        }
    }

    m_pendingProperties = PDFContentTextProperties();
    updateGlyphCard();
    notifyChanged();
    return isApplied;
}

bool PDFAppEditContentTextEditor::joinLines(size_t position)
{
    PDFAppEditContentContext* context = m_context.data();
    if (!context || !isTyping() || !context->isNodeChangeable(m_node) || position >= m_model.getItemCount())
    {
        return false;
    }

    // The line before is an empty line (its zero spacer goes): the caret goes to the start of the joined line, which takes
    // its place; else it stays at the place of the removed line break, behind the last item of the line before
    const std::vector<PDFContentTextLine>& lines = m_model.getLines();
    const size_t lineIndex = m_model.getItems()[position].line;
    const bool isPreviousEmpty = lineIndex > 0 && lineIndex < lines.size() && lines[lineIndex - 1].itemCount == 1 &&
                                 !m_model.getItems()[lines[lineIndex - 1].firstItem].isGlyph();

    QPointer<PDFAppEditContentTextEditor> guard(this);
    const PDFContentTextWrapOptions wrapOptions = getWrap(m_node);
    const std::optional<PDFContentTextWrapOptions> wrap = wrapOptions.isEnabled ? std::make_optional(wrapOptions) : std::nullopt;
    const bool isApplied = executeTextCommand(PDFContentTextCommands::createJoinLines(m_node, position, wrap));
    if (!guard || PDFDeferredDeletion::isRetired(this) || !m_context)
    {
        return false;
    }

    if (isApplied)
    {
        reloadModel();
        m_caret = std::min(isPreviousEmpty ? position - 1 : position, m_model.getItemCount());
        m_anchor = m_caret;
        m_isCaretAtLineStart = isPreviousEmpty && PDFAppEditContentTextEditHelper::isLineBoundary(m_model, m_caret);
        m_pendingProperties = PDFContentTextProperties();
        updateGlyphCard();
    }
    notifyChanged();
    return isApplied;
}

void PDFAppEditContentTextEditor::showTypingNotices(const std::vector<PDFContentTextEncoding>& encodings, const QString& text, size_t position, bool isInActualText)
{
    PDFAppEditContentContext* context = m_context.data();
    if (!context)
    {
        return;
    }

    // The first character of each kind names the notice (frames -text-fallback, -text-missing-glyph)
    const QList<uint> codePoints = text.toUcs4();
    std::optional<char32_t> fallback;
    std::optional<char32_t> withoutFont;
    for (size_t i = 0; i < encodings.size() && i < size_t(codePoints.size()); ++i)
    {
        if (encodings[i] == PDFContentTextEncoding::WithoutFont && !withoutFont)
        {
            withoutFont = char32_t(codePoints[qsizetype(i)]);
        }
        else if (encodings[i] == PDFContentTextEncoding::Fallback && !fallback)
        {
            fallback = char32_t(codePoints[qsizetype(i)]);
        }
    }

    const QString fontName = PDFAppEditContentTextEditHelper::getFontName(m_model, position > 0 ? position - 1 : 0, 1);
    PDFAppEditContentNoticeRequest request;
    request.kind = PDFAppEditContentNoticeRequest::Kind::Event;
    if (withoutFont)
    {
        context->showNotice(createEncodingNotice(PDFContentTextEncoding::WithoutFont, *withoutFont, fontName));
    }
    else if (fallback)
    {
        context->showNotice(createEncodingNotice(PDFContentTextEncoding::Fallback, *fallback, fontName));
    }
    else if (isInActualText)
    {
        request.id = QString::fromLatin1(NOTICE_ACTUAL_TEXT);
        request.severity = PDFAppEditContentNoticeRequest::Severity::Information;
        request.title = tr("The text has an alternate wording");
        request.text = tr("Copy and search use the Actual text of its tag, which this edit does not change when it differed from the text. Edit it in the Tag card.");
        context->showNotice(request);
    }
}

bool PDFAppEditContentTextEditor::insertText(const QString& text)
{
    if (!isTyping() || text.isEmpty())
    {
        return false;
    }
    m_preedit.clear();
    const auto [first, count] = getSelection();
    return replace(first, count, text);
}

bool PDFAppEditContentTextEditor::deleteBackward(bool isWord)
{
    if (!isTyping())
    {
        return false;
    }
    const auto [first, count] = getSelection();
    if (count > 0)
    {
        return replace(first, count, QString());
    }
    if (m_caret == 0)
    {
        return false;
    }
    if (m_isCaretAtLineStart && PDFAppEditContentTextEditHelper::isLineBoundary(m_model, m_caret))
    {
        // Backspace at the start of a line removes the line break: the line continues the line above
        return joinLines(m_caret);
    }
    const size_t start = isWord ? std::min(m_model.getPreviousWordStart(m_caret), m_caret - 1) : m_caret - 1;
    return replace(start, m_caret - start, QString());
}

bool PDFAppEditContentTextEditor::deleteForward(bool isWord)
{
    if (!isTyping())
    {
        return false;
    }
    const auto [first, count] = getSelection();
    if (count > 0)
    {
        return replace(first, count, QString());
    }
    if (m_caret >= m_model.getItemCount())
    {
        return false;
    }
    if (!m_isCaretAtLineStart && PDFAppEditContentTextEditHelper::isLineBoundary(m_model, m_caret))
    {
        // Delete at the end of a line removes the line break: the next line continues this one
        return joinLines(m_caret);
    }
    const size_t end = isWord ? std::max(m_model.getNextWordEnd(m_caret), m_caret + 1) : m_caret + 1;
    return replace(m_caret, std::min(end, m_model.getItemCount()) - m_caret, QString());
}

void PDFAppEditContentTextEditor::setCaret(size_t position, bool isExtending, bool isLineStart)
{
    if (!isTyping())
    {
        return;
    }
    m_caret = std::min(position, m_model.getItemCount());
    if (!isExtending)
    {
        m_anchor = m_caret;
    }
    m_isCaretAtLineStart = isLineStart && PDFAppEditContentTextEditHelper::isLineBoundary(m_model, m_caret);
    m_pendingProperties = PDFContentTextProperties();
    m_preedit.clear();
    updateGlyphCard();
    notifyChanged();
}

void PDFAppEditContentTextEditor::moveCaret(Move move, bool isExtending)
{
    if (!isTyping())
    {
        return;
    }

    using H = PDFAppEditContentTextEditHelper;
    const size_t count = m_model.getItemCount();
    const auto [first, selected] = getSelection();
    const std::vector<PDFContentTextLine>& lines = m_model.getLines();
    const size_t line = H::getCaretLineIndex(m_model, m_caret, m_isCaretAtLineStart);
    size_t position = m_caret;
    bool isLineStart = false;

    switch (move)
    {
        case Move::Left:
            if (selected > 0 && !isExtending)
            {
                position = first;
                isLineStart = H::isLineBoundary(m_model, position);
            }
            else if (m_isCaretAtLineStart && H::isLineBoundary(m_model, m_caret))
            {
                // From the start of a line to the end of the line above (the same position)
                isLineStart = false;
            }
            else if (m_caret > 0)
            {
                position = m_caret - 1;
                isLineStart = H::isLineBoundary(m_model, position);
            }
            break;

        case Move::Right:
            if (selected > 0 && !isExtending)
            {
                position = first + selected;
            }
            else if (!m_isCaretAtLineStart && H::isLineBoundary(m_model, m_caret))
            {
                isLineStart = true;
            }
            else if (m_caret < count)
            {
                position = m_caret + 1;
            }
            break;

        case Move::WordLeft:
            position = m_caret > 0 ? std::min(m_model.getPreviousWordStart(m_caret), m_caret - 1) : 0;
            isLineStart = H::isLineBoundary(m_model, position);
            break;

        case Move::WordRight:
            position = m_caret < count ? std::max(m_model.getNextWordEnd(m_caret), m_caret + 1) : count;
            break;

        case Move::LineStart:
            position = line < lines.size() ? lines[line].firstItem : 0;
            isLineStart = line > 0;
            break;

        case Move::LineEnd:
            position = line < lines.size() ? lines[line].firstItem + lines[line].itemCount : count;
            break;

        case Move::TextStart:
            position = 0;
            break;

        case Move::TextEnd:
            position = count;
            break;

        case Move::LineUp:
        case Move::LineDown:
        {
            position = getVerticalPosition(move == Move::LineUp);
            const size_t targetLine = move == Move::LineUp ? (line > 0 ? line - 1 : 0) : std::min(line + 1, lines.empty() ? size_t(0) : lines.size() - 1);
            isLineStart = targetLine > 0 && targetLine < lines.size() && lines[targetLine].firstItem == position;
            break;
        }
    }

    setCaret(position, isExtending, isLineStart);
}

size_t PDFAppEditContentTextEditor::getVerticalPosition(bool isUp) const
{
    const std::vector<PDFContentTextLine>& lines = m_model.getLines();
    const size_t line = PDFAppEditContentTextEditHelper::getCaretLineIndex(m_model, m_caret, m_isCaretAtLineStart);
    if (lines.empty() || (isUp && line == 0))
    {
        return 0;
    }
    if (!isUp && line + 1 >= lines.size())
    {
        return m_model.getItemCount();
    }

    // The point of the caret moved onto the base line of the target line (its own line space)
    const PDFContentTextLine& target = lines[isUp ? line - 1 : line + 1];
    const QPointF caret = m_model.getCaretLine(m_caret, m_isCaretAtLineStart).p1();
    bool isInvertible = false;
    const QTransform inverse = target.matrix.inverted(&isInvertible);
    if (!isInvertible)
    {
        return isUp ? target.firstItem : target.firstItem + target.itemCount;
    }
    const QPointF local = inverse.map(caret);
    const QPointF onLine = target.matrix.map(QPointF(local.x(), 0.0));

    // The nearest boundary of the items of the target line
    size_t best = target.firstItem;
    qreal bestDistance = std::numeric_limits<qreal>::infinity();
    for (size_t position = target.firstItem; position <= target.firstItem + target.itemCount; ++position)
    {
        const QLineF candidate = m_model.getCaretLine(position, position == target.firstItem);
        const qreal distance = QLineF(candidate.p1(), onLine).length();
        if (distance < bestDistance)
        {
            bestDistance = distance;
            best = position;
        }
    }
    return best;
}

void PDFAppEditContentTextEditor::setCaretAt(const QPointF& scenePoint, bool isExtending)
{
    if (!isTyping())
    {
        return;
    }
    bool isInvertible = false;
    const QTransform inverse = getTextMatrix().inverted(&isInvertible);
    if (!isInvertible)
    {
        return;
    }

    const QPointF point = inverse.map(scenePoint);
    const size_t position = m_model.hitTest(point);

    // A boundary of two lines: the caret is drawn in the line nearer to the point
    bool isLineStart = false;
    const std::vector<PDFContentTextLine>& lines = m_model.getLines();
    for (size_t i = 1; i < lines.size(); ++i)
    {
        if (lines[i].firstItem == position)
        {
            bool isFirstInvertible = false;
            bool isSecondInvertible = false;
            const QPointF inNext = lines[i].matrix.inverted(&isFirstInvertible).map(point);
            const QPointF inPrevious = lines[i - 1].matrix.inverted(&isSecondInvertible).map(point);
            isLineStart = isFirstInvertible && (!isSecondInvertible || std::abs(inNext.y()) <= std::abs(inPrevious.y()));
            break;
        }
    }
    setCaret(position, isExtending, isLineStart);
}

void PDFAppEditContentTextEditor::selectWordAt(const QPointF& scenePoint)
{
    if (!isTyping())
    {
        return;
    }
    bool isInvertible = false;
    const QTransform inverse = getTextMatrix().inverted(&isInvertible);
    if (!isInvertible)
    {
        return;
    }
    const size_t position = m_model.hitTest(inverse.map(scenePoint));
    const auto [first, end] = m_model.getWordAt(position);
    if (end > first)
    {
        setCaret(first, false, PDFAppEditContentTextEditHelper::isLineBoundary(m_model, first));
        setCaret(end, true);
    }
    else
    {
        // No word at the point (a spacer, a punctuation): the one item there
        setCaret(position, false);
        if (position < m_model.getItemCount())
        {
            setCaret(position + 1, true);
        }
    }
}

void PDFAppEditContentTextEditor::selectLineAt(const QPointF& scenePoint)
{
    if (!isTyping())
    {
        return;
    }
    setCaretAt(scenePoint, false);
    const std::vector<PDFContentTextLine>& lines = m_model.getLines();
    const size_t line = PDFAppEditContentTextEditHelper::getCaretLineIndex(m_model, m_caret, m_isCaretAtLineStart);
    if (line < lines.size())
    {
        setCaret(lines[line].firstItem, false, line > 0);
        setCaret(lines[line].firstItem + lines[line].itemCount, true);
    }
}

void PDFAppEditContentTextEditor::selectAll()
{
    if (!isTyping())
    {
        return;
    }
    setCaret(0, false);
    setCaret(m_model.getItemCount(), true);
}

bool PDFAppEditContentTextEditor::keyPress(QKeyEvent* event)
{
    if (!isTyping() || !m_context || !m_context->isEditingAllowed())
    {
        return false;
    }

    const Qt::KeyboardModifiers modifiers = event->modifiers();
    const bool isShift = modifiers.testFlag(Qt::ShiftModifier);
    const bool isControl = modifiers.testFlag(Qt::ControlModifier) && !modifiers.testFlag(Qt::AltModifier);
    switch (event->key())
    {
        case Qt::Key_Left:
            moveCaret(isControl ? Move::WordLeft : Move::Left, isShift);
            return true;

        case Qt::Key_Right:
            moveCaret(isControl ? Move::WordRight : Move::Right, isShift);
            return true;

        case Qt::Key_Up:
            moveCaret(Move::LineUp, isShift);
            return true;

        case Qt::Key_Down:
            moveCaret(Move::LineDown, isShift);
            return true;

        case Qt::Key_Home:
            moveCaret(isControl ? Move::TextStart : Move::LineStart, isShift);
            return true;

        case Qt::Key_End:
            moveCaret(isControl ? Move::TextEnd : Move::LineEnd, isShift);
            return true;

        case Qt::Key_PageUp:
            moveCaret(Move::TextStart, isShift);
            return true;

        case Qt::Key_PageDown:
            moveCaret(Move::TextEnd, isShift);
            return true;

        case Qt::Key_Backspace:
            deleteBackward(isControl);
            return true;

        case Qt::Key_Delete:
            deleteForward(isControl);
            return true;

        case Qt::Key_Return:
        case Qt::Key_Enter:
            // R10-13: Ctrl+Enter is Apply Changes of the shell (zadani_gui.md 4.20), never a line break
            if (modifiers.testFlag(Qt::ControlModifier))
            {
                return false;
            }
            insertText(QStringLiteral("\n"));
            return true;

        case Qt::Key_Tab:
        case Qt::Key_Backtab:
            // Tab is not typed and does nothing (zadani_gui.md 4.17); Ctrl+Tab is the window's
            return !modifiers.testFlag(Qt::ControlModifier);

        default:
            break;
    }

    if (PDFAppEditContentTextEditHelper::isTextKey(event))
    {
        insertText(event->text());
        return true;
    }
    return false;
}

void PDFAppEditContentTextEditor::inputMethod(QInputMethodEvent* event)
{
    if (!isTyping())
    {
        return;
    }

    // The committed text goes into the model, the preedit text is only drawn (underlined)
    const QString commit = event->commitString();
    m_preedit = event->preeditString();
    m_preeditCursor = int(m_preedit.size());
    for (const QInputMethodEvent::Attribute& attribute : event->attributes())
    {
        if (attribute.type == QInputMethodEvent::Cursor)
        {
            m_preeditCursor = std::clamp(attribute.start, 0, int(m_preedit.size()));
        }
    }

    if (!commit.isEmpty() && PDFAppEditContentTextEditHelper::isPrintable(commit))
    {
        const QString preedit = m_preedit;
        const int preeditCursor = m_preeditCursor;
        QPointer<PDFAppEditContentTextEditor> guard(this);
        insertText(commit);
        if (guard)
        {
            m_preedit = preedit;
            m_preeditCursor = preeditCursor;
            notifyChanged();
        }
        return;
    }
    notifyChanged();
}

PDFAppToolCommandState PDFAppEditContentTextEditor::getCommandState(const QString& commandId) const
{
    if (!isTyping())
    {
        return PDFAppToolCommandState::NotHandled;
    }
    if (commandId == PDFAppCommands::selectAll() || commandId == PDFAppCommands::paste() || commandId == PDFAppCommands::deleteSelection())
    {
        return PDFAppToolCommandState::Enabled;
    }
    if (commandId == PDFAppCommands::copy() || commandId == PDFAppCommands::cut())
    {
        return hasSelection() ? PDFAppToolCommandState::Enabled : PDFAppToolCommandState::Disabled;
    }
    return PDFAppToolCommandState::NotHandled;
}

void PDFAppEditContentTextEditor::handleCommand(const QString& commandId)
{
    if (commandId == PDFAppCommands::selectAll())
    {
        selectAll();
    }
    else if (commandId == PDFAppCommands::copy())
    {
        copy();
    }
    else if (commandId == PDFAppCommands::cut())
    {
        cut();
    }
    else if (commandId == PDFAppCommands::paste())
    {
        paste();
    }
    else if (commandId == PDFAppCommands::deleteSelection())
    {
        deleteForward(false);
    }
}

bool PDFAppEditContentTextEditor::copy()
{
    const QString text = getSelectedText();
    if (text.isEmpty())
    {
        return false;
    }

    // Nothing is written to the clipboard without the permission - the same check as the copy of objects (the dialog is
    // foreign code: guarded)
    QPointer<PDFAppEditContentTextEditor> guard(this);
    const bool isAllowed = PDFAppEditContentClipboard::isCopyAllowed(m_context.data());
    if (!guard || !isAllowed || PDFDeferredDeletion::isRetired(this))
    {
        return false;
    }
    // The plain text and the own format of the clipboard of P23 (characters: no nodes, the text only), filled now
    PDFAppEditContentClipboardData data;
    data.instanceId = PDFAppEditContentClipboard::getInstanceId();
    data.pageIndex = m_context ? m_context->getPageIndex() : -1;
    data.plainText = PDFAppEditContentClipboard::normalizePlainText(text, nullptr);
    QMimeData* mimeData = new QMimeData();
    PDFAppEditContentClipboard::fillMimeData(mimeData, data);
    if (!mimeData->hasText())
    {
        mimeData->setText(text);
    }
    QGuiApplication::clipboard()->setMimeData(mimeData);
    return true;
}

bool PDFAppEditContentTextEditor::cut()
{
    if (!copy())
    {
        return false;
    }
    const auto [first, count] = getSelection();
    return replace(first, count, QString());
}

QString PDFAppEditContentTextEditor::getPastedText(const QString& clipboardText)
{
    if (clipboardText.size() > PDFContentTextModel::MAXIMUM_TEXT_LENGTH)
    {
        return QString();
    }

    QString text = clipboardText;
    text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    text.replace(QChar(u'\r'), QChar(u'\n'));
    text.replace(QChar(u'\t'), QChar(u' '));
    for (const char32_t codePoint : text.toUcs4())
    {
        if (codePoint != U'\n' && (codePoint < 0x20 || codePoint == 0x7F || PDFContentTextModel::isRefusedCharacter(codePoint)))
        {
            return QString();
        }
    }
    return text;
}

bool PDFAppEditContentTextEditor::paste()
{
    if (!isTyping() || !m_context)
    {
        return false;
    }

    // Reading the clipboard is hostile input (zadani_gui.md 4.22, zadani_overeni.md 6.2): the own format of P23 (its text),
    // else the plain text - both bounded by their readers; a wrong text pastes nothing
    const QMimeData* mimeData = QGuiApplication::clipboard()->mimeData();
    QString clipboardText;
    QString errorText;
    PDFAppEditContentNoticeRequest request;
    request.id = QString::fromLatin1(NOTICE_CLIPBOARD);
    request.kind = PDFAppEditContentNoticeRequest::Kind::Event;
    request.severity = PDFAppEditContentNoticeRequest::Severity::Warning;
    request.title = tr("The clipboard cannot be pasted");
    if (const std::optional<PDFAppEditContentClipboardData> data = mimeData ? PDFAppEditContentClipboard::readMimeData(mimeData, &errorText) : std::nullopt)
    {
        if (data->plainText.isEmpty() && (!data->content.isEmpty() || !data->nodes.empty()))
        {
            // Ctrl+V pastes a text or the own format: objects without a text end the typing and go to the Paste of the
            // clipboard (queued: it runs from the event loop, when the Select tool is active). Typing ends as by Esc - the
            // tool of typing returns to Select, so the pasted objects can be clicked and dragged; the last call (its
            // signals may close the tool)
            m_context->triggerAction(QString::fromLatin1(PDFAppEditContentActionIds::PASTE));
            endTypingFromEventLoop();
            return true;
        }
        clipboardText = data->plainText;
    }
    else if (!errorText.isEmpty())
    {
        // R10-10: a refused own format says the reason of its reader (and pastes nothing, not even a text beside it)
        request.text = errorText + QLatin1Char(' ') + tr("Copy the content again.");
        m_context->showNotice(request);
        return false;
    }
    else if (const std::optional<QString> plainText = mimeData ? PDFAppEditContentClipboard::readPlainText(mimeData, &errorText) : std::nullopt)
    {
        // The reader of P23 bounds the text (its size accepted); a control character of the text as it is on the
        // clipboard still pastes nothing here (getPastedText)
        clipboardText = mimeData->text();
    }
    else if (!errorText.isEmpty())
    {
        // R10-10: the reason of the reader of the plain text
        request.text = errorText;
        m_context->showNotice(request);
        return false;
    }
    if (clipboardText.isEmpty())
    {
        return false;
    }
    const QString text = getPastedText(clipboardText);
    if (text.isEmpty())
    {
        request.text = tr("Its text is longer than %Ln characters or contains control characters. Copy a shorter plain text and paste it again.", nullptr, int(PDFContentTextModel::MAXIMUM_TEXT_LENGTH));
        m_context->showNotice(request);
        return false;
    }
    return insertText(text);
}

bool PDFAppEditContentTextEditor::setProperties(const PDFContentTextProperties& properties)
{
    PDFAppEditContentContext* context = m_context.data();
    if (!context || properties.isEmpty() || !context->isEditingAllowed())
    {
        return false;
    }

    QPointer<PDFAppEditContentTextEditor> guard(this);
    rememberFont(properties);
    if (m_isNewTextPending && !isTyping())
    {
        // R10 item 14: the card shows and changes the properties the first character of the new text gets
        PDFAppEditContentTextEditHelper::mergeProperties(&m_pendingProperties, properties, true);
        if (m_pendingProperties.renderingMode)
        {
            // Contract 6, rule 3a: a family, whose face cannot be embedded, writes the text in a Type 3 font, which takes
            // no rendering mode - the mode is forgotten, so that the disabled rows of the card show what the text gets
            PDFContentFontRequest request;
            request.family = getNewTextFamily();
            PDFContentFontProvider* provider = context->getSession() ? context->getSession()->getFontProvider() : nullptr;
            if (!provider || !provider->isEmbeddable(request))
            {
                m_pendingProperties.renderingMode = std::nullopt;
            }
        }
        notifyChanged();
        return true;
    }

    if (isTyping())
    {
        if (!context->isNodeChangeable(m_node))
        {
            return false;
        }

        if (properties.leading)
        {
            // The line spacing of the whole typed text (the card shows the lines of the text, not of the characters)
            PDFContentTextProperties leading;
            leading.leading = properties.leading;
            const bool isApplied = executeTextCommand(PDFContentTextCommands::createSetTextProperties(m_node, 0, m_model.getItemCount(), leading));
            if (guard && isApplied)
            {
                reloadModel();
                notifyChanged();
            }
            return isApplied;
        }

        const auto [first, count] = getSelection();
        if (count == 0)
        {
            // Without a selection the card acts on the next typed character (zadani_gui.md 4.17)
            PDFAppEditContentTextEditHelper::mergeProperties(&m_pendingProperties, properties, false);
            notifyChanged();
            return true;
        }

        const bool isApplied = executeTextCommand(PDFContentTextCommands::createSetTextProperties(m_node, first, count, properties));
        if (guard && isApplied)
        {
            reloadModel();
            notifyChanged();
        }
        return isApplied;
    }

    // The text objects of the changeable selection, each as a whole (one undo step)
    std::vector<PDFContentNodeReference> texts;
    const PDFContentContainerPointer container = context->getContainer();
    for (const PDFContentNodeReference& node : context->getChangeableSelection())
    {
        const PDFContentNodePointer pointer = container && node.container == container->getKey() ? container->getNode(node.node) : PDFContentNodePointer();
        if (pointer && pointer->getKind() == PDFContentNodeKind::TextObject)
        {
            texts.push_back(node);
        }
    }
    if (texts.empty())
    {
        return false;
    }

    // A command of the core asks to select the text it changed (selectionChangeRequested): the selection of all the texts
    // is given back after the macro
    const std::vector<PDFContentNodeReference> selection = context->getSelection()->getNodes();
    bool isApplied = false;
    context->beginMacro(tr("Text properties"));
    for (const PDFContentNodeReference& text : texts)
    {
        const PDFContentTextModel model = PDFContentTextCommands::getModel(context->getSession(), text);
        isApplied = executeTextCommand(PDFContentTextCommands::createSetTextProperties(text, 0, model.getItemCount(), properties)) || isApplied;
        if (!guard || !m_context)
        {
            return false;
        }
    }
    m_context->endMacro();
    restoreSelection(selection);
    return isApplied;
}

PDFContentTextWrapOptions PDFAppEditContentTextEditor::getWrap(const PDFContentNodeReference& text) const
{
    auto it = m_wraps.find(text);
    return it != m_wraps.cend() ? it->second : PDFContentTextWrapOptions();
}

bool PDFAppEditContentTextEditor::setWrap(const PDFContentTextWrapOptions& wrap)
{
    PDFAppEditContentContext* context = m_context.data();
    if (!context || !context->isEditingAllowed())
    {
        return false;
    }

    if (m_isNewTextPending && !isTyping())
    {
        // A pending new text (R10 item 14): the wrap of its block - on only with a width (the drag of the tool)
        if (!wrap.isEnabled)
        {
            m_newTextWidth = std::nullopt;
        }
        else if (wrap.width > 0.0)
        {
            m_newTextWidth = wrap.width;
        }
        m_newTextAlignment = wrap.alignment;
        notifyChanged();
        return true;
    }

    std::vector<PDFContentNodeReference> texts;
    if (isTyping())
    {
        if (context->isNodeChangeable(m_node))
        {
            texts.push_back(m_node);
        }
    }
    else
    {
        const PDFContentContainerPointer container = context->getContainer();
        for (const PDFContentNodeReference& node : context->getChangeableSelection())
        {
            const PDFContentNodePointer pointer = container && node.container == container->getKey() ? container->getNode(node.node) : PDFContentNodePointer();
            if (pointer && pointer->getKind() == PDFContentNodeKind::TextObject)
            {
                texts.push_back(node);
            }
        }
    }
    if (texts.empty())
    {
        return false;
    }

    QPointer<PDFAppEditContentTextEditor> guard(this);
    const std::vector<PDFContentNodeReference> selection = context->getSelection()->getNodes();
    if (!wrap.isEnabled)
    {
        // Off: the lines keep their breaks, nothing is laid out again (no command, no undo step); each text keeps its width
        for (const PDFContentNodeReference& text : texts)
        {
            PDFContentTextWrapOptions textWrap = getWrap(text);
            textWrap.isEnabled = false;
            textWrap.alignment = wrap.alignment;
            m_wraps[text] = textWrap;
        }
        notifyChanged();
        return true;
    }

    // The text is laid out again by the wrap (one undo step for all). R10-6: the width of each text - the one given,
    // else its own wrap width, else its widest line. R10-5: the copy of the wrap is written only for a text, whose command
    // was applied; the step keeps the wraps before and after it for undo / redo.
    std::vector<WrapChange> changes;
    context->beginMacro(tr("Wrap text"));
    for (const PDFContentNodeReference& text : texts)
    {
        const PDFContentTextModel model = PDFContentTextCommands::getModel(context->getSession(), text);
        const PDFContentTextWrapOptions before = getWrap(text);
        PDFContentTextWrapOptions textWrap = wrap;
        if (!(textWrap.width > 0.0))
        {
            textWrap.width = before.width > 0.0 ? before.width : PDFAppEditContentTextCards::getLineWidth(model);
        }
        if (!(textWrap.width > 0.0))
        {
            continue;
        }

        PDFContentTextProperties properties;
        properties.wrap = textWrap;
        const bool isTextApplied = executeTextCommand(PDFContentTextCommands::createSetTextProperties(text, 0, model.getItemCount(), properties));
        if (!guard || !m_context)
        {
            return false;
        }
        if (isTextApplied)
        {
            m_wraps[text] = textWrap;
            changes.push_back(WrapChange{ text, before, textWrap });
        }
    }
    m_context->endMacro();
    const bool isApplied = !changes.empty();
    recordWrapStep(std::move(changes));
    restoreSelection(selection);
    if (guard)
    {
        if (isTyping())
        {
            reloadModel();
        }
        notifyChanged();
    }
    return isApplied;
}

bool PDFAppEditContentTextEditor::setBlockWidth(PDFReal width, PDFReal leadingShift)
{
    PDFAppEditContentContext* context = m_context.data();
    if (!context || !isTyping() || !context->isEditingAllowed() || !context->isNodeChangeable(m_node) || !(width > 0.0) || !std::isfinite(leadingShift))
    {
        return false;
    }
    const PDFContentTextWrapOptions before = getWrap(m_node);
    if (!before.isEnabled)
    {
        return false;
    }

    // The leading handle moves the start of the lines along the base line of the first line (in the default space of the
    // container - a rotated or skewed text along its own axis), then the width is set: the trailing edge stays
    QPointer<PDFAppEditContentTextEditor> guard(this);
    const PDFContentNodeReference text = m_node;
    const std::vector<PDFContentNodeReference> selection = context->getSelection()->getNodes();
    PDFContentTextWrapOptions wrap = before;
    wrap.width = width;
    bool isApplied = true;
    context->beginMacro(tr("Wrap text"));
    if (std::abs(leadingShift) > 1e-9)
    {
        const std::vector<PDFContentTextLine>& lines = m_model.getLines();
        const QTransform lineToContainer = lines.empty() ? m_model.getMatrix() : lines.front().matrix * m_model.getMatrix();
        const QPointF origin = lineToContainer.map(QPointF(0.0, 0.0));
        const QPointF axis = lineToContainer.map(QPointF(1.0, 0.0)) - origin;
        const qreal length = std::hypot(axis.x(), axis.y());
        isApplied = length > 0.0;
        if (isApplied)
        {
            const QPointF move = axis / length * leadingShift;
            isApplied = executeTextCommand(PDFContentCommandFactory::createTransform({ text }, QTransform::fromTranslate(move.x(), move.y())));
            if (!guard || !m_context)
            {
                return false;
            }
        }
    }
    if (isApplied)
    {
        PDFContentTextProperties properties;
        properties.wrap = wrap;
        const PDFContentTextModel model = PDFContentTextCommands::getModel(context->getSession(), text);
        isApplied = executeTextCommand(PDFContentTextCommands::createSetTextProperties(text, 0, model.getItemCount(), properties));
        if (!guard || !m_context)
        {
            return false;
        }
    }
    m_context->endMacro();
    if (isApplied)
    {
        m_wraps[text] = wrap;
        recordWrapStep({ WrapChange{ text, before, wrap } });
    }
    restoreSelection(selection);
    if (guard)
    {
        reloadModel();
        notifyChanged();
    }
    return isApplied;
}

void PDFAppEditContentTextEditor::recordWrapStep(std::vector<WrapChange> changes)
{
    const PDFContentEditSession* session = m_context ? m_context->getSession() : nullptr;
    const PDFContentUndoStack* stack = session ? session->getUndoStack() : nullptr;
    const PDFContentUndoStack::Step* step = stack ? stack->getUndoStep() : nullptr;
    if (changes.empty() || !step || step->commands.empty())
    {
        return;
    }

    // The steps the stack has dropped (undone and replaced, over its limit) are forgotten: bounded by the steps of the stack
    m_wrapSteps.erase(std::remove_if(m_wrapSteps.begin(), m_wrapSteps.end(), PDFAppEditContentTextEditHelper::isExpiredStep<WrapStep>), m_wrapSteps.end());
    m_wrapSteps.push_back(WrapStep{ step->commands.front(), std::move(changes) });
    const PDFContentUndoStack::Step* redoStep = stack->getRedoStep();
    m_knownUndoCommand = step->commands.front();
    m_knownRedoCommand = redoStep && !redoStep->commands.empty() ? std::weak_ptr<PDFContentCommand>(redoStep->commands.front()) : std::weak_ptr<PDFContentCommand>();
}

void PDFAppEditContentTextEditor::followUndoStack()
{
    const PDFContentEditSession* session = m_context ? m_context->getSession() : nullptr;
    const PDFContentUndoStack* stack = session ? session->getUndoStack() : nullptr;
    if (!stack || stack->isMacroOpen())
    {
        // Inside of a macro the stack shows no step; the macro of this object records its step itself
        return;
    }

    const PDFContentUndoStack::Step* undoStep = stack->getUndoStep();
    const PDFContentUndoStack::Step* redoStep = stack->getRedoStep();
    const PDFContentCommandPointer top = undoStep && !undoStep->commands.empty() ? undoStep->commands.front() : PDFContentCommandPointer();
    const PDFContentCommandPointer next = redoStep && !redoStep->commands.empty() ? redoStep->commands.front() : PDFContentCommandPointer();
    const PDFContentCommandPointer knownTop = m_knownUndoCommand.lock();
    const PDFContentCommandPointer knownNext = m_knownRedoCommand.lock();
    m_knownUndoCommand = top;
    m_knownRedoCommand = next;

    // The step, which was on the top, is the next one now: it was undone; the step, which was the next one, is on the top:
    // it was redone. Every other change is a new step (or a merge), which sets no wrap of its own here.
    const bool isUndo = next && next == knownTop;
    const bool isRedo = !isUndo && top && top == knownNext;
    if (!isUndo && !isRedo)
    {
        return;
    }
    const PDFContentCommandPointer& command = isUndo ? next : top;
    for (const WrapStep& step : m_wrapSteps)
    {
        if (step.command.lock() == command)
        {
            for (const WrapChange& change : step.changes)
            {
                m_wraps[change.text] = isUndo ? change.before : change.after;
            }
        }
    }
}

void PDFAppEditContentTextEditor::rememberFont(const PDFContentTextProperties& properties)
{
    if (properties.font && !properties.font->family.isEmpty())
    {
        m_lastFontFamily = properties.font->family;
    }
    if (properties.fontSize && *properties.fontSize > 0.0)
    {
        m_lastFontSize = properties.fontSize;
    }
}

QString PDFAppEditContentTextEditor::getNewTextFamily() const
{
    if (m_pendingProperties.font && !m_pendingProperties.font->family.isEmpty())
    {
        return m_pendingProperties.font->family;
    }
    return m_lastFontFamily.value_or(QGuiApplication::font().family());
}

PDFReal PDFAppEditContentTextEditor::getNewTextFontSize() const
{
    if (m_pendingProperties.fontSize && *m_pendingProperties.fontSize > 0.0)
    {
        return *m_pendingProperties.fontSize;
    }
    return m_lastFontSize.value_or(NEW_TEXT_FONT_SIZE);
}

PDFContentTextWrapOptions PDFAppEditContentTextEditor::getNewTextWrap() const
{
    PDFContentTextWrapOptions wrap;
    wrap.isEnabled = m_newTextWidth.has_value();
    wrap.width = m_newTextWidth.value_or(0.0);
    wrap.alignment = m_newTextAlignment;
    return wrap;
}

void PDFAppEditContentTextEditor::restoreSelection(const std::vector<PDFContentNodeReference>& nodes)
{
    // Only the nodes, which still exist (a refused or a partial macro leaves them all)
    PDFAppEditContentContext* context = m_context.data();
    const PDFContentContainerPointer container = context ? context->getContainer() : PDFContentContainerPointer();
    if (!container || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }
    std::vector<PDFContentNodeReference> existing;
    existing.reserve(nodes.size());
    for (const PDFContentNodeReference& node : nodes)
    {
        if (node.container == container->getKey() && container->getNode(node.node))
        {
            existing.push_back(node);
        }
    }
    if (existing != context->getSelection()->getNodes())
    {
        context->getSelection()->setNodes(existing);
    }
}

bool PDFAppEditContentTextEditor::startNewText(const QPointF& scenePoint, std::optional<PDFReal> width)
{
    PDFAppEditContentContext* context = m_context.data();
    if (!context || !context->isEditingAllowed() || !context->getContainer() || PDFDeferredDeletion::isRetired(this))
    {
        return false;
    }

    QPointer<PDFAppEditContentTextEditor> guard(this);
    endTyping();
    if (!guard || !m_context)
    {
        return false;
    }

    // R10-3: the new text is the selection of the user until its first character makes it an object - no object stays
    // selected (a selection of an object later ends the pending text); this start is not such a selection
    if (!m_context->getSelection()->isEmpty())
    {
        m_context->getSelection()->clear();
        if (!guard || !m_context || PDFDeferredDeletion::isRetired(this))
        {
            return false;
        }
    }

    m_isNewTextPending = true;
    m_newTextOrigin = scenePoint;
    m_newTextWidth = width && *width > 0.0 ? width : std::nullopt;
    m_newTextAlignment = PDFContentTextAlignment::Left;
    m_pendingProperties = PDFContentTextProperties();
    installViewFilter();
    if (QWidget* view = m_context->getView())
    {
        // The input method of the view (no focus item of the scene yet): the first committed text creates the text
        view->setAttribute(Qt::WA_InputMethodEnabled, true);
    }

    // R10 item 14: the card Text is shown from the start of the new text (the stack asks the entries again)
    m_context->setCardRequested(QString::fromLatin1(PDFAppEditContentCardIds::TEXT), true);
    if (!guard || !m_context || PDFDeferredDeletion::isRetired(this))
    {
        return false;
    }
    notifyChanged();
    return true;
}

void PDFAppEditContentTextEditor::cancelNewText()
{
    if (!m_isNewTextPending)
    {
        return;
    }
    m_isNewTextPending = false;
    m_newTextWidth = std::nullopt;
    m_pendingProperties = PDFContentTextProperties();
    QPointer<PDFAppEditContentTextEditor> guard(this);
    if (m_context && !PDFDeferredDeletion::isRetired(this))
    {
        m_context->setCardRequested(QString::fromLatin1(PDFAppEditContentCardIds::TEXT), false);
    }
    if (guard)
    {
        notifyChanged();
    }
}

bool PDFAppEditContentTextEditor::createNewText(const QString& text)
{
    PDFAppEditContentContext* context = m_context.data();
    if (!context || !m_isNewTextPending || !context->isEditingAllowed())
    {
        return false;
    }

    const PDFContentNodeReference root = context->getEditedRoot();
    if (!root.isValid())
    {
        return false;
    }

    // The place in the default space of the edited container (the page; a group of the page has the same space)
    QPointF origin = m_newTextOrigin;
    if (std::optional<QTransform> containerToPage = PDFAppEditContentGeometryHelper::getContainerToPageMatrix(*context->getSession(), root.container, context->getIsolationPath()))
    {
        bool isInvertible = false;
        const QTransform pageToContainer = containerToPage->inverted(&isInvertible);
        if (isInvertible)
        {
            origin = pageToContainer.map(origin);
        }
    }

    // The font of a new text (R10 item 14): the one set by the card for this text, else the last one the user set by the
    // card in this tool, else the font of the user interface (frame -text-new-box: Inter) at 12 pt - a fallback font of the
    // session: an embedded subset of the font, or a Type 3 font of its outlines (QE.1: embedded either way, so the
    // standard Helvetica gives no advantage)
    PDFContentNewTextOptions options;
    options.font.family = getNewTextFamily();
    options.fontSize = getNewTextFontSize();
    if (m_newTextWidth)
    {
        // A block drawn by dragging wraps its lines (zadani_jadro.md 4.7, frame -text-new-box)
        options.wrap.isEnabled = true;
        options.wrap.width = *m_newTextWidth;
        options.wrap.alignment = m_newTextAlignment;
    }

    // The other properties set by the card before the first character are given to it in the same undo step
    PDFContentTextProperties remaining = m_pendingProperties;
    remaining.font = std::nullopt;
    remaining.fontSize = std::nullopt;
    const bool isWithProperties = !remaining.isEmpty();

    QPointer<PDFAppEditContentTextEditor> guard(this);
    if (isWithProperties)
    {
        context->beginMacro(tr("Typing"));
    }
    const PDFContentCommandPointer command = PDFContentTextCommands::createAddText(root, -1, origin, text, options);
    const bool isAdded = executeTextCommand(command);
    if (!guard || !m_context)
    {
        return false;
    }
    if (!isAdded)
    {
        if (isWithProperties)
        {
            m_context->endMacro();
        }
        return false;
    }

    // The new text object (an added TextObject of the change)
    const PDFContentContainerPointer container = m_context->getSession()->getContainer(root.container);
    PDFContentNodeReference newText;
    for (const PDFContentNodeReference& node : command->getChange().addedNodes)
    {
        const PDFContentNodePointer pointer = container && node.container == root.container ? container->getNode(node.node) : PDFContentNodePointer();
        if (pointer && pointer->getKind() == PDFContentNodeKind::TextObject)
        {
            newText = node;
            break;
        }
    }
    if (newText.isValid() && isWithProperties)
    {
        const PDFContentTextModel model = PDFContentTextCommands::getModel(m_context->getSession(), newText);
        if (model.getRangeState(0, model.getItemCount()).hasType3)
        {
            // Contract 6, rule 3b: a glyph of the new text is in a Type 3 font all the same (another font of the computer
            // wrote the character, or the subsetter refused its glyph) - the command would refuse the rendering mode and
            // the other properties with it
            remaining.renderingMode = std::nullopt;
        }
        if (!remaining.isEmpty())
        {
            executeTextCommand(PDFContentTextCommands::createSetTextProperties(newText, 0, model.getItemCount(), remaining));
            if (!guard || !m_context)
            {
                return false;
            }
        }
    }
    if (isWithProperties)
    {
        m_context->endMacro();
    }
    if (!newText.isValid())
    {
        return false;
    }

    m_lastNewText = newText;
    if (options.wrap.isEnabled)
    {
        // R10-5: the wrap of the new block belongs to the step, which made it (undo / redo of the step)
        m_wraps[newText] = options.wrap;
        recordWrapStep({ WrapChange{ newText, PDFContentTextWrapOptions(), options.wrap } });
    }
    m_isNewTextPending = false;
    m_newTextWidth = std::nullopt;
    m_pendingProperties = PDFContentTextProperties();
    m_context->setCardRequested(QString::fromLatin1(PDFAppEditContentCardIds::TEXT), false);
    if (!guard || !m_context || PDFDeferredDeletion::isRetired(this))
    {
        return false;
    }
    return beginTyping(newText);
}

void PDFAppEditContentTextEditor::openMenu(const QPoint& globalPosition)
{
    PDFAppEditContentContext* context = m_context.data();
    if (!context || !isTyping() || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    if (m_menu)
    {
        QMenu* oldMenu = m_menu.data();
        m_menu = nullptr;
        oldMenu->close();
        PDFDeferredDeletion::retire(oldMenu);
    }

    // The small menu of typing (owner 2026-11-28): by popup(), the rows call the routed commands from the event loop
    QWidget* dialogParent = context->getView() ? context->getView() : context->getDialogParent();
    QMenu* menu = new QMenu(dialogParent ? dialogParent->window() : nullptr);
    menu->setObjectName(QStringLiteral("editContentTypingMenu"));
    PDFDeferredDeletion::setOwner(menu, this);
    if (dialogParent)
    {
        menu->setLayoutDirection(dialogParent->layoutDirection());
    }

    const std::vector<std::pair<QString, QString>> rows = { { PDFAppCommands::cut(), tr("Cut") },
                                                            { PDFAppCommands::copy(), tr("Copy") },
                                                            { PDFAppCommands::paste(), tr("Paste") },
                                                            { PDFAppCommands::selectAll(), tr("Select All") } };
    for (const auto& [commandId, title] : rows)
    {
        QAction* action = menu->addAction(title);
        action->setObjectName(QStringLiteral("editContentTypingMenuAction-") + commandId);
        action->setData(commandId);
        action->setEnabled(getCommandState(commandId) == PDFAppToolCommandState::Enabled);

        // The key is shown only (the routed command of the application takes it)
        const QKeySequence key = getCommandKey(context, commandId);
        if (!key.isEmpty())
        {
            action->setShortcut(key);
            action->setShortcutContext(Qt::WidgetShortcut);
        }
    }

    // FX12 A.11 (owner 2026-11-29): Split Text of the object menu as the fifth row - the same entry, its title and its
    // rule of enabling; the row triggers the entry from the event loop (it ends typing and splits at the caret)
    const QString splitId = QString::fromLatin1(PDFAppEditContentActionIds::SPLIT_TEXT);
    if (const PDFAppEditContentActionEntry* split = context->getRegistry() ? context->getRegistry()->findAction(splitId) : nullptr)
    {
        menu->addSeparator();
        QAction* action = menu->addAction(split->getTitle(context));
        action->setObjectName(QStringLiteral("editContentTypingMenuAction-") + splitId);
        action->setProperty(PDFAppEditContentTextEditHelper::MENU_ACTION_PROPERTY, splitId);
        action->setEnabled(split->isVisible(context) && split->isEnabled(context));
    }

    connect(menu, &QMenu::triggered, this, &PDFAppEditContentTextEditor::onMenuTriggered);
    m_menu = menu;
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->popup(globalPosition);
}

void PDFAppEditContentTextEditor::onMenuTriggered(QAction* action)
{
    // Only the request: Qt reads the menu after triggered, the command runs from the event loop (both calls queue)
    if (action && m_context)
    {
        const QString actionId = action->property(PDFAppEditContentTextEditHelper::MENU_ACTION_PROPERTY).toString();
        if (!actionId.isEmpty())
        {
            m_context->triggerAction(actionId);
        }
        else
        {
            m_context->handleApplicationCommand(action->data().toString());
        }
    }
}

QKeySequence PDFAppEditContentTextEditor::getCommandKey(const PDFAppEditContentContext* context, const QString& commandId)
{
    // The key of the command as the user has it now (as PDFAppEditContentMenus shows the keys of the routed commands)
    const PDFDocumentToolGUI* gui = context ? context->getGUI() : nullptr;
    const PDFAppContext* appContext = gui ? gui->getContext() : nullptr;
    const PDFAppCommandRegistry* commandRegistry = appContext ? appContext->getCommandRegistry() : nullptr;
    const PDFAppCommand* command = commandRegistry ? commandRegistry->findCommand(commandId) : nullptr;
    if (command)
    {
        PDFAppCommandRegistry::UserShortcuts userShortcuts;
        if (appContext->getDatabase())
        {
            PDFDatabaseError error;
            userShortcuts = appContext->getShortcuts().getShortcuts(&error);
            if (error.isError())
            {
                userShortcuts.clear();
            }
        }
        return commandRegistry->getActiveShortcut(command->id, userShortcuts);
    }

    // Without the application (a test of the context alone): the standard keys
    if (commandId == PDFAppCommands::cut())
    {
        return QKeySequence(QKeySequence::Cut);
    }
    if (commandId == PDFAppCommands::copy())
    {
        return QKeySequence(QKeySequence::Copy);
    }
    if (commandId == PDFAppCommands::paste())
    {
        return QKeySequence(QKeySequence::Paste);
    }
    if (commandId == PDFAppCommands::selectAll())
    {
        return QKeySequence(QKeySequence::SelectAll);
    }
    return QKeySequence();
}

PDFAppEditContentNoticeRequest PDFAppEditContentTextEditor::createEncodingNotice(PDFContentTextEncoding encoding, char32_t character, const QString& fontName)
{
    // The texts of the frames -text-missing-glyph and -text-fallback, word by word
    PDFAppEditContentNoticeRequest request;
    request.kind = PDFAppEditContentNoticeRequest::Kind::Event;
    const QString characterText = QString::fromUcs4(&character, 1);
    switch (encoding)
    {
        case PDFContentTextEncoding::WithoutFont:
            request.id = QString::fromLatin1(NOTICE_NO_FONT);
            request.severity = PDFAppEditContentNoticeRequest::Severity::Error;
            request.title = tr("No font has the character “%1”").arg(characterText);
            request.text = tr("Neither the embedded font %1 nor a font of this computer contains it, so a fallback font cannot be made. The character is shown as an empty box and cannot be written: select it and choose another font in the Text card, or delete it; otherwise Apply Changes reports it as an error.").arg(fontName);
            break;

        case PDFContentTextEncoding::Fallback:
            request.id = QString::fromLatin1(NOTICE_FALLBACK_FONT);
            request.severity = PDFAppEditContentNoticeRequest::Severity::Warning;
            request.title = tr("Fallback font used");
            request.text = tr("The character “%1” is not in the embedded subset of %2. It is written with a fallback font made from the system font %2, so the line stays readable and searchable.").arg(characterText, fontName);
            break;

        default:
            break;
    }
    return request;
}

int PDFAppEditContentTextEditor::getCharacterCount(const PDFContentTextModel& model, size_t first, size_t count)
{
    const size_t itemCount = model.getItemCount();
    if (first >= itemCount || count == 0)
    {
        return 0;
    }
    const size_t last = first + std::min(count, itemCount - first);

    // The text of the range (spacers, which read as a space, are in it), the line breaks left out; a glyph without a
    // Unicode value is a character, which getText leaves out
    int characters = 0;
    for (const char32_t codePoint : model.getText(first, last - first).toUcs4())
    {
        characters += codePoint != U'\n' ? 1 : 0;
    }
    const std::vector<PDFContentTextModelItem>& items = model.getItems();
    for (size_t i = first; i < last; ++i)
    {
        characters += items[i].isGlyph() && items[i].text.isEmpty() ? 1 : 0;
    }
    return characters;
}

void PDFAppEditContentTextEditor::installViewFilter()
{
    QWidget* view = m_context ? m_context->getView() : nullptr;
    if (!view || view == m_filteredView || PDFDeferredDeletion::isRetired(view))
    {
        return;
    }

    if (m_filteredView)
    {
        QObject::disconnect(m_viewNotifierConnection);
        removeViewFilter();
    }

    // The keys of a pending new text (the view itself) and the right click inside of the typed text (its viewport)
    m_filteredView = view;
    PDFDeferredDeletion::installEventFilter(view, this, this);
    if (PDFAppEditContentView* contentView = qobject_cast<PDFAppEditContentView*>(view))
    {
        PDFDeferredDeletion::installEventFilter(contentView->viewport(), this, this);
    }
    m_viewNotifierConnection = PDFDeferredDeletion::connect(PDFDeferredDeletion::getNotifier(view), &PDFLifetimeNotifier::aboutToBeDeleted, this, &PDFAppEditContentTextEditor::onViewAboutToBeDeleted);
}

void PDFAppEditContentTextEditor::removeViewFilter()
{
    if (QObject* view = m_filteredView.data())
    {
        view->removeEventFilter(this);
        if (PDFAppEditContentView* contentView = qobject_cast<PDFAppEditContentView*>(view))
        {
            contentView->viewport()->removeEventFilter(this);
        }
    }
    m_filteredView = nullptr;
}

bool PDFAppEditContentTextEditor::eventFilter(QObject* watched, QEvent* event)
{
    PDFAppEditContentView* view = qobject_cast<PDFAppEditContentView*>(m_filteredView.data());
    if (!view || PDFDeferredDeletion::isRetired(this) || !m_context)
    {
        return BaseClass::eventFilter(watched, event);
    }

    if (watched == view && m_isNewTextPending)
    {
        // A pending new text: the printable keys and the input method create the text (no text object exists, so the
        // scene has no typing item with the focus yet); the other keys go to the view and the tool (Esc ends it)
        switch (event->type())
        {
            case QEvent::ShortcutOverride:
                if (PDFAppEditContentTextEditHelper::isTextKey(static_cast<QKeyEvent*>(event)))
                {
                    event->accept();
                    return true;
                }
                break;

            case QEvent::KeyPress:
            {
                QKeyEvent* keyEvent = static_cast<QKeyEvent*>(event);
                if (PDFAppEditContentTextEditHelper::isTextKey(keyEvent))
                {
                    event->accept();
                    createNewText(keyEvent->text());
                    return true;
                }
                break;
            }

            case QEvent::InputMethod:
            {
                QInputMethodEvent* inputEvent = static_cast<QInputMethodEvent*>(event);
                event->accept();
                if (!inputEvent->commitString().isEmpty() && PDFAppEditContentTextEditHelper::isPrintable(inputEvent->commitString()))
                {
                    createNewText(inputEvent->commitString());
                }
                return true;
            }

            case QEvent::InputMethodQuery:
            {
                QInputMethodQueryEvent* queryEvent = static_cast<QInputMethodQueryEvent*>(event);
                if (queryEvent->queries().testFlag(Qt::ImEnabled))
                {
                    queryEvent->setValue(Qt::ImEnabled, true);
                }
                if (queryEvent->queries().testFlag(Qt::ImCursorRectangle))
                {
                    const QPoint point = view->mapFromScene(m_newTextOrigin);
                    queryEvent->setValue(Qt::ImCursorRectangle, QRect(point.x(), point.y() - 12, 1, 14));
                }
                queryEvent->accept();
                return true;
            }

            default:
                break;
        }
    }

    if (watched == view->viewport() && event->type() == QEvent::ContextMenu && isTyping())
    {
        // A right click inside of the typed text: the menu of typing (outside of it the view ended typing at the press)
        QContextMenuEvent* menuEvent = static_cast<QContextMenuEvent*>(event);
        PDFAppEditContentScene* scene = m_scene.data();
        PDFAppEditContentTypingItem* item = scene ? scene->getTypingItem() : nullptr;
        const QPointF scenePoint = view->mapToScene(menuEvent->pos());
        if (item && (menuEvent->reason() != QContextMenuEvent::Mouse || item->isTypingHit(scenePoint)))
        {
            event->accept();
            const QPoint position = menuEvent->reason() == QContextMenuEvent::Mouse ? menuEvent->globalPos() : view->viewport()->mapToGlobal(view->mapFromScene(getCaretLine().p1()));
            openMenu(position);
            return true;
        }
    }

    return BaseClass::eventFilter(watched, event);
}

void PDFAppEditContentTextEditor::onTypingEnded(const PDFContentNodeReference& textObject)
{
    // The end of typing of a text, which a change removed (its state is gone already): the tool is left, nothing deleted
    const bool isRemovedText = !m_node.isValid() && m_removedNode.isValid() && textObject == m_removedNode;
    if (!isRemovedText && (textObject != m_node || !m_node.isValid()))
    {
        return;
    }

    m_removedNode = PDFContentNodeReference();
    if (!isRemovedText)
    {
        deleteIfEmpty();
    }
    clearState();
    closeMenu();
    QPointer<PDFAppEditContentTextEditor> guard(this);
    updateGlyphCard();
    if (!guard)
    {
        return;
    }

    // The tool of typing returns to Select now, synchronously: the view gives the press, which ended typing, to the
    // active tool right after this signal (a click outside selects the object under the pointer); the tool Text ends
    // its gesture (Select, unless Multiple)
    if (!m_isEnding)
    {
        leaveTypingTool();
    }
    if (guard && !PDFDeferredDeletion::isRetired(this))
    {
        announceState();
        Q_EMIT stateChanged();
    }
}

void PDFAppEditContentTextEditor::leaveTypingTool()
{
    if (PDFAppEditContentToolController* controller = m_context && !PDFDeferredDeletion::isRetired(this) ? m_context->getToolController() : nullptr)
    {
        if (controller->getActiveToolId() == QLatin1String(PDFAppEditContentToolIds::TEXT_EDIT))
        {
            controller->activateSelectTool();
        }
        else if (controller->getActiveToolId() == QLatin1String(PDFAppEditContentToolIds::TEXT))
        {
            controller->finishGesture();
        }
    }
}

void PDFAppEditContentTextEditor::endTypingFromEventLoop()
{
    // As by Esc: the scene ends typing (onTypingEnded returns to Select); when the scene has stopped already (a removed
    // text, whose signal is still queued) the state ends here and the tool leaves typing too
    PDFAppEditContentScene* scene = getScene();
    if (scene && scene->isTyping() && scene->getTypingNode() == m_node)
    {
        scene->endTyping();
        return;
    }
    QPointer<PDFAppEditContentTextEditor> guard(this);
    endTyping();
    if (guard)
    {
        leaveTypingTool();
    }
}

void PDFAppEditContentTextEditor::onSelectionChanged()
{
    // R10-3: never inside of the emission of the selection (the end switches the tool, which commits the cards)
    if ((!isTyping() && !m_isNewTextPending) || m_isRestoringSelection || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // A change made by a command (its request to select the nodes it changed, the pruning of removed nodes - inside of the
    // emission of the session) is no choice of the user: typing goes on, the selection becomes the typed text again
    const bool isByUser = !m_context || (!m_context->getSession()->isExecuting() && !m_isModelChangeTurn);
    m_isSelectionChangedByUser = m_isSelectionChangedByUser || isByUser;
    if (m_isSelectionCheckQueued)
    {
        return;
    }
    m_isSelectionCheckQueued = true;
    QMetaObject::invokeMethod(this, &PDFAppEditContentTextEditor::onQueuedSelectionCheck, Qt::QueuedConnection);
}

void PDFAppEditContentTextEditor::onQueuedSelectionCheck()
{
    m_isSelectionCheckQueued = false;
    m_isModelChangeTurn = false;
    const bool isByUser = std::exchange(m_isSelectionChangedByUser, false);
    PDFAppEditContentContext* context = m_context.data();
    if (!context || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // The state is read again now: the selection may have come back to the typed text in the same turn
    if (m_isNewTextPending && !isTyping())
    {
        if (!context->getSelection()->isEmpty())
        {
            cancelNewText();
        }
        return;
    }
    if (!isTyping() || PDFAppEditContentTextEditHelper::isSelectionOf(context, m_node))
    {
        return;
    }

    // A command of the typed text asks to select the nodes it changed - the shows inside of the text: the selection is the
    // typed text again (the tree, the canvas and the cards show the text), typing goes on
    const PDFContentContainerPointer container = context->getSession()->getContainer(m_node.container);
    const bool isTextThere = container && container->getNode(m_node.node);
    if (isTextThere && (!isByUser || PDFAppEditContentTextEditHelper::isSelectionInside(context, m_node)))
    {
        // This change is no choice of the user either (onSelectionChanged ignores it)
        QPointer<PDFAppEditContentTextEditor> guard(this);
        m_isRestoringSelection = true;
        context->getSelection()->setNode(m_node);
        if (guard)
        {
            m_isRestoringSelection = false;
        }
        return;
    }

    // Typing ends as by Esc: the tool of typing returns to Select, the selection stays the user's
    endTypingFromEventLoop();
}

void PDFAppEditContentTextEditor::onEditingAboutToStop()
{
    // A text emptied by typing is deleted before Preview or a run, while the editing is still allowed; its own undo step
    // as at the end of typing. Typing ends with it (the scene sees the text removed). An undo is no such stop: it takes
    // the typing back and typing goes on.
    PDFAppEditContentContext* context = m_context.data();
    if (!context || !isTyping() || m_isExecuting || PDFDeferredDeletion::isRetired(this) || !context->isEditingAllowed())
    {
        return;
    }
    const PDFContentTextModel model = PDFContentTextCommands::getModel(context->getSession(), m_node);
    if (model.isValid() && model.getGlyphCount() == 0 && context->isNodeChangeable(m_node))
    {
        executeTextCommand(PDFContentCommandFactory::createDelete({ m_node }));
    }
}

void PDFAppEditContentTextEditor::onSceneAboutToBeDeleted(QObject* object)
{
    // The end of the scene ends typing without a signal (order 1 and 2 of zadani_gui.md 4.14): only forget
    if (object == m_scene.data() || !m_scene)
    {
        m_scene = nullptr;
        clearState();
        closeMenu();
        m_isNewTextPending = false;
    }
}

void PDFAppEditContentTextEditor::onViewAboutToBeDeleted(QObject* object)
{
    if (object == m_filteredView.data() || !m_filteredView)
    {
        m_filteredView = nullptr;
        m_isNewTextPending = false;
    }
}

void PDFAppEditContentTextEditor::onModelChanged(const PDFContentChange& change)
{
    // R10-5: an undo / redo of a step, which set wraps, gives the texts their wraps of that step (before anything reads
    // a wrap: the next typed character is laid out by it)
    followUndoStack();
    if (!isTyping())
    {
        return;
    }

    // The session asks to select the nodes of the change right after this signal (selectionChangeRequested, outside of
    // its emission): a change of the selection in this turn is the command's, not the user's (R10-3)
    m_isModelChangeTurn = true;
    if (!m_isSelectionCheckQueued && !PDFDeferredDeletion::isRetired(this))
    {
        m_isSelectionCheckQueued = true;
        QMetaObject::invokeMethod(this, &PDFAppEditContentTextEditor::onQueuedSelectionCheck, Qt::QueuedConnection);
    }

    // Does the change touch the typed text (the node, a child of it)? The model of the session is in its new state.
    const PDFContentContainerPointer container = m_context ? m_context->getSession()->getContainer(m_node.container) : PDFContentContainerPointer();
    bool hasNodes = false;
    bool isTouched = false;
    bool isRemoved = false;
    const std::vector<const std::vector<PDFContentNodeReference>*> lists = { &change.changedNodes, &change.addedNodes, &change.removedNodes };
    for (const std::vector<PDFContentNodeReference>* list : lists)
    {
        for (const PDFContentNodeReference& node : *list)
        {
            hasNodes = true;
            if (node == m_node)
            {
                isTouched = true;
                isRemoved = isRemoved || list == &change.removedNodes;
            }
            else if (!isTouched && container && node.container == m_node.container && list != &change.removedNodes)
            {
                const PDFContentNodePointer parent = container->getParent(node.node);
                isTouched = parent && parent->getId() == m_node.node;
            }
        }
    }

    const bool isGone = !container || !container->getNode(m_node.node) || container->getNode(m_node.node)->getKind() != PDFContentNodeKind::TextObject;
    if (isRemoved || isGone)
    {
        // The scene ends typing (typingEnded, queued) when it sees the change. The state is forgotten now: an undo or a
        // redo of the same turn may bring the text back, and the queued end must not delete it then - it only leaves the
        // tool of typing
        m_removedNode = m_node;
        clearState();
        return;
    }

    if (!isTouched && hasNodes && !m_isExecuting)
    {
        // A command of another node or of another page (an undo of it): typing ends (zadani_gui.md 4.17). Never inside
        // of the emission of modelChanged (the end switches the tool, which commits the cards): from the event loop.
        queueEnd();
        return;
    }

    if (isTouched)
    {
        const bool isForeign = !m_isExecuting;
        PDFContentTextModel before;
        if (isForeign)
        {
            // A change of another kind (undo, redo, Find's Replace, a card): the marks of the last typed characters go
            m_fallbackItems.clear();
            m_withoutFontItems.clear();
            before = std::move(m_model);
        }
        reloadModel();
        if (isForeign)
        {
            // R10-7: the caret at the end of the changed range, the selected characters dropped (the selection would cover
            // other characters now, which the next key would replace)
            m_caret = std::min(PDFAppEditContentTextEditHelper::getChangedRangeEnd(before, m_model), m_model.getItemCount());
            m_anchor = m_caret;
            m_isCaretAtLineStart = false;
            m_pendingProperties = PDFContentTextProperties();
            m_preedit.clear();
        }
        updateGlyphCard();
        notifyChanged();
    }
}

void PDFAppEditContentTextEditor::requestSelectTool()
{
    QMetaObject::invokeMethod(this, &PDFAppEditContentTextEditor::onQueuedSelectTool, Qt::QueuedConnection);
}

void PDFAppEditContentTextEditor::onQueuedSelectTool()
{
    PDFAppEditContentToolController* controller = m_context && !PDFDeferredDeletion::isRetired(this) ? m_context->getToolController() : nullptr;
    if (controller && controller->getActiveToolId() == QLatin1String(PDFAppEditContentToolIds::TEXT_EDIT) && !isTyping())
    {
        controller->activateSelectTool();
    }
}

void PDFAppEditContentTextEditor::queueEnd()
{
    m_queuedEndNode = m_node;
    if (!m_isEndQueued)
    {
        m_isEndQueued = true;
        QMetaObject::invokeMethod(this, &PDFAppEditContentTextEditor::onQueuedEnd, Qt::QueuedConnection);
    }
}

void PDFAppEditContentTextEditor::onQueuedEnd()
{
    m_isEndQueued = false;
    if (m_queuedEndNode != m_node || !isTyping() || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // Typing ends as by Esc: the tool of typing returns to Select
    endTypingFromEventLoop();
}

void PDFAppEditContentTextEditor::onEditorStateChanged(const PDFContentNodeReference& node)
{
    // The typed text locked or hidden (an invalid node: any node of the container, a batch of Lock / Hide): typing ends
    if (!isTyping() || !m_context || node.container != m_node.container || (node.node.isValid() && node != m_node))
    {
        return;
    }
    if (!m_context->isNodeChangeable(m_node) || m_context->getSession()->isNodeHidden(m_node))
    {
        queueEnd();
    }
}

void PDFAppEditContentTextEditor::onSessionReplaced()
{
    // A new session: the nodes of the old one are gone (the scene ends typing itself), the wraps and the steps belong to
    // them; the menu of typing goes with typing
    clearState();
    closeMenu();
    m_wraps.clear();
    m_wrapSteps.clear();
    m_knownUndoCommand.reset();
    m_knownRedoCommand.reset();
    m_isNewTextPending = false;
    m_lastNewText = PDFContentNodeReference();
    m_removedNode = PDFContentNodeReference();
    connectSession();
}

void PDFAppEditContentTextEditor::onPageChanged()
{
    // The place of a pending new text belongs to the page before
    cancelNewText();
}

void PDFAppEditContentTextEditor::retire()
{
    // The end of the tool: typing ends without a command (the scene is retired with the canvas), the menu with this
    // object (its owner); the timer stops (clearState)
    clearState();
    m_isNewTextPending = false;
    m_isSelectionCheckQueued = false;
    m_removedNode = PDFContentNodeReference();
    removeViewFilter();
}

// ---------------------------------------------------------------- PDFAppEditContentTextEditItem

PDFAppEditContentTextEditItem::PDFAppEditContentTextEditItem(PDFAppEditContentContext* context) :
    PDFAppEditContentTypingItem(nullptr),
    m_context(context)
{
    // The paint gets the exposed rectangle (the blink of the caret repaints only the caret)
    setFlag(QGraphicsItem::ItemUsesExtendedStyleOption, true);
}

PDFAppEditContentTextEditItem::~PDFAppEditContentTextEditItem() = default;

PDFAppEditContentTextEditor* PDFAppEditContentTextEditItem::getEditor() const
{
    return PDFAppEditContentTextEditor::get(m_context.data());
}

QRectF PDFAppEditContentTextEditItem::boundingRect() const
{
    return m_boundingRect;
}

void PDFAppEditContentTextEditItem::retireChildren()
{
    PDFAppEditContentScene* scene = dynamic_cast<PDFAppEditContentScene*>(this->scene());
    for (QGraphicsItem* child : m_glyphItems)
    {
        if (scene)
        {
            scene->retireTypingChild(child);
        }
        else
        {
            delete child;
        }
    }
    m_glyphItems.clear();
    m_glyphLine = size_t(-1);
    m_glyphVersion = 0;
}

void PDFAppEditContentTextEditItem::refresh()
{
    PDFAppEditContentTextEditor* editor = getEditor();
    PDFAppEditContentContext* context = m_context.data();
    prepareGeometryChange();
    if (!editor || !context || !editor->isTyping())
    {
        m_text.reset();
        m_glyphPaths.clear();
        m_glyphBoxes.clear();
        m_textNode = PDFContentNodeReference();
        m_textVersion = 0;
        m_lineBoxes.clear();
        m_objectBox = QRectF();
        m_boundingRect = QRectF();
        retireChildren();
        update();
        return;
    }

    const PDFContentTextModel& model = editor->getModel();
    const QTransform matrix = editor->getTextMatrix();
    const PDFContentContainerPointer container = context->getSession()->getContainer(editor->getTextNode().container);
    const PDFAppEditContentScene* scene = dynamic_cast<const PDFAppEditContentScene*>(this->scene());
    const quint64 containerVersion = container ? container->getVersion() : 0;
    const std::vector<PDFContentTextLine>& lines = model.getLines();
    const QLineF caret = editor->getCaretLine();

    // R10-12: the display text, the paths of its glyphs and the boxes of the lines only for another text or a new version
    // of the container (a move of the caret, a key without a change of the model: the caret only); R10-18: the display
    // context of the scene (its color management), as the canvas draws the text
    if (!m_text || editor->getTextNode() != m_textNode || containerVersion != m_textVersion)
    {
        m_textNode = editor->getTextNode();
        m_textVersion = containerVersion;
        ++m_textReadCount;
        const PDFContentDisplayContext displayContext = scene ? scene->getDisplayContext() : PDFAppEditContentCardTools::getDisplayContext(context);
        m_text = container ? PDFContentDisplay::getText(*container, editor->getTextNode().node, displayContext) : PDFContentDisplayTextPointer();
        m_glyphPaths.clear();
        m_glyphBoxes.clear();
        if (m_text)
        {
            m_glyphPaths.reserve(m_text->glyphs.size());
            m_glyphBoxes.reserve(m_text->glyphs.size());
            for (const PDFContentDisplayGlyph& glyph : m_text->glyphs)
            {
                m_glyphPaths.push_back(glyph.outline ? glyph.outline->createPath(glyph.matrix) : QPainterPath());
                m_glyphBoxes.push_back(glyph.outline ? m_glyphPaths.back().controlPointRect() : glyph.matrix.map(QPolygonF(glyph.cell)).boundingRect());
            }
        }

        // The box of each line (the quads of its items in the line space) and of the whole object
        m_lineBoxes.clear();
        QRectF objectBox;
        for (const PDFContentTextLine& line : lines)
        {
            bool isInvertible = false;
            const QTransform toLine = line.matrix.inverted(&isInvertible);
            QRectF lineRectangle;
            for (size_t i = line.firstItem; i < line.firstItem + line.itemCount && i < model.getItemCount(); ++i)
            {
                const QPolygonF quad = model.getItemQuad(i);
                lineRectangle = lineRectangle.united(isInvertible ? toLine.map(quad).boundingRect() : quad.boundingRect());
            }
            const QPolygonF box = isInvertible ? (line.matrix * matrix).map(QPolygonF(lineRectangle)) : matrix.map(QPolygonF(lineRectangle));
            m_lineBoxes.push_back(box);
            objectBox = objectBox.united(box.boundingRect());
        }
        m_linesBox = objectBox;

        // The middle of the lines in the line space of the first one (the height of the width handles)
        m_blockMiddleY = 0.0;
        if (!lines.empty())
        {
            bool isInvertible = false;
            const QTransform sceneToFirstLine = (lines.front().matrix * matrix).inverted(&isInvertible);
            if (isInvertible && !m_lineBoxes.empty())
            {
                qreal minimum = std::numeric_limits<qreal>::infinity();
                qreal maximum = -std::numeric_limits<qreal>::infinity();
                for (const QPolygonF& box : m_lineBoxes)
                {
                    for (const QPointF& point : box)
                    {
                        const qreal y = sceneToFirstLine.map(point).y();
                        minimum = std::min(minimum, y);
                        maximum = std::max(maximum, y);
                    }
                }
                if (std::isfinite(minimum) && std::isfinite(maximum))
                {
                    m_blockMiddleY = (minimum + maximum) / 2.0;
                }
            }
        }
    }

    // An empty text (the caret only) has the box of the caret
    const QRectF objectBox = m_linesBox.isNull() ? QRectF(caret.p1(), caret.p2()).normalized() : m_linesBox;
    m_objectBox = objectBox;

    const qreal pixelSize = scene ? scene->getPixelSize() : 1.0;
    QRectF bounds = objectBox.united(QRectF(caret.p1(), caret.p2()).normalized());
    if (m_text && !m_text->boundingBox.isNull())
    {
        bounds = bounds.united(m_text->boundingBox);
    }
    const qreal margin = 48.0 * pixelSize;
    m_boundingRect = bounds.adjusted(-margin, -margin, margin, margin);

    // The children of the line of the caret (KE.1): a box per glyph and spacer, rebuilt when the line or the version of the
    // container changes; at most MAXIMUM_GLYPH_ITEMS around the caret
    const size_t caretLine = model.getLines().empty() ? size_t(-1) : model.getLineOfPosition(editor->getCaret());
    const quint64 version = container ? container->getVersion() : 0;
    if (caretLine != m_glyphLine || version != m_glyphVersion)
    {
        retireChildren();
        if (caretLine < lines.size())
        {
            const PDFContentTextLine& line = lines[caretLine];
            const size_t lineEnd = std::min(line.firstItem + line.itemCount, model.getItemCount());
            const size_t half = PDFAppEditContentTextEditor::MAXIMUM_GLYPH_ITEMS / 2;
            const size_t caretPosition = std::clamp(editor->getCaret(), line.firstItem, lineEnd);
            const size_t first = caretPosition > line.firstItem + half ? caretPosition - half : line.firstItem;
            const size_t end = std::min(lineEnd, first + PDFAppEditContentTextEditor::MAXIMUM_GLYPH_ITEMS);
            for (size_t i = first; i < end; ++i)
            {
                const PDFContentTextModelItem& item = model.getItems()[i];
                QGraphicsPolygonItem* child = new QGraphicsPolygonItem(matrix.map(model.getItemQuad(i)), this);
                child->setPen(PDFAppEditContentTextEditHelper::getAccentPen(1.0));
                child->setBrush(Qt::NoBrush);
                child->setOpacity(item.isGlyph() ? 0.30 : 0.20);
                child->setAcceptedMouseButtons(Qt::NoButton);
                child->setAcceptHoverEvents(false);
                child->setFlag(QGraphicsItem::ItemIsFocusable, false);
                m_glyphItems.push_back(child);
            }
            m_glyphLine = caretLine;
            m_glyphVersion = version;
        }
    }
    update();
}

bool PDFAppEditContentTextEditItem::getBlockSpace(QTransform* blockToScene, qreal* xScale, qreal* middleY) const
{
    const PDFAppEditContentTextEditor* editor = getEditor();
    if (!editor || !editor->isTyping() || editor->getModel().getLines().empty())
    {
        return false;
    }

    // The line space of the first line in the scene; x of the block in points along the base line (the unit of the width
    // of the wrap - PDFAppEditContentTextCards::getLineWidth), y as the line space
    const QTransform lineToScene = editor->getModel().getLines().front().matrix * editor->getTextMatrix();
    const QPointF origin = lineToScene.map(QPointF(0.0, 0.0));
    const QPointF axis = lineToScene.map(QPointF(1.0, 0.0)) - origin;
    const qreal scale = std::hypot(axis.x(), axis.y());
    if (!(scale > 0.0) || !std::isfinite(scale))
    {
        return false;
    }
    *blockToScene = QTransform::fromScale(1.0 / scale, 1.0) * lineToScene;
    *xScale = scale;
    *middleY = m_blockMiddleY;
    return true;
}

std::optional<qreal> PDFAppEditContentTextEditItem::getBlockX(const QPointF& scenePoint) const
{
    // The pointer in the space of the text (R10 item 16: a rotated or skewed text by the inverse of its matrix)
    QTransform blockToScene;
    qreal scale = 1.0;
    qreal middle = 0.0;
    bool isInvertible = false;
    const QTransform sceneToBlock = getBlockSpace(&blockToScene, &scale, &middle) ? blockToScene.inverted(&isInvertible) : QTransform();
    if (!isInvertible)
    {
        return std::nullopt;
    }
    return sceneToBlock.map(scenePoint).x();
}

std::optional<QPointF> PDFAppEditContentTextEditItem::getWidthHandle() const
{
    const PDFAppEditContentTextEditor* editor = getEditor();
    QTransform blockToScene;
    qreal scale = 1.0;
    qreal middle = 0.0;
    if (!editor || !editor->getWrap(editor->getTextNode()).isEnabled || !getBlockSpace(&blockToScene, &scale, &middle))
    {
        return std::nullopt;
    }

    // The trailing edge of the block (its width along the base line; 4 px outside, as the frame), in the middle of the lines
    const PDFAppEditContentScene* scene = dynamic_cast<const PDFAppEditContentScene*>(this->scene());
    const qreal outside = 4.0 * (scene ? scene->getPixelSize() : 1.0);
    return blockToScene.map(QPointF(editor->getWrap(editor->getTextNode()).width + outside, middle));
}

std::optional<QPointF> PDFAppEditContentTextEditItem::getLeadingWidthHandle() const
{
    const PDFAppEditContentTextEditor* editor = getEditor();
    QTransform blockToScene;
    qreal scale = 1.0;
    qreal middle = 0.0;
    if (!editor || !editor->getWrap(editor->getTextNode()).isEnabled || !getBlockSpace(&blockToScene, &scale, &middle))
    {
        return std::nullopt;
    }

    // The leading edge: the start of the lines (4 px outside)
    const PDFAppEditContentScene* scene = dynamic_cast<const PDFAppEditContentScene*>(this->scene());
    const qreal outside = 4.0 * (scene ? scene->getPixelSize() : 1.0);
    return blockToScene.map(QPointF(-outside, middle));
}

QRectF PDFAppEditContentTextEditItem::getCaretRectangle() const
{
    PDFAppEditContentTextEditor* editor = getEditor();
    if (!editor || !editor->isTyping())
    {
        return QRectF();
    }
    const QLineF caret = editor->getCaretLine();
    return mapFromScene(QRectF(caret.p1(), caret.p2()).normalized().adjusted(-0.5, 0.0, 0.5, 0.0)).boundingRect();
}

void PDFAppEditContentTextEditItem::paint(QPainter* painter, const QStyleOptionGraphicsItem* option, QWidget* widget)
{
    Q_UNUSED(widget);
    ++m_paintCount;

    PDFAppEditContentTextEditor* editor = getEditor();
    if (!editor || !editor->isTyping())
    {
        return;
    }

    using H = PDFAppEditContentTextEditHelper;
    PDFPainterStateGuard guard(painter);
    painter->setRenderHint(QPainter::Antialiasing, true);
    const PDFAppEditContentScene* scene = dynamic_cast<const PDFAppEditContentScene*>(this->scene());
    const qreal pixelSize = scene ? scene->getPixelSize() : 1.0;
    const PDFContentTextModel& model = editor->getModel();
    const QTransform matrix = editor->getTextMatrix();
    const QColor accent = H::getThemeColor(PDFThemeColors::BgAccent);

    // The text itself (the scene hides the item of the text object while it is typed in): the outlines of the glyphs in
    // the fill color of their runs, a glyph without an outline as its cell. Only the glyphs, which meet the exposed
    // rectangle, are drawn (a null rectangle: all of them) - the blink of the caret exposes the caret only.
    if (m_text)
    {
        const bool isInvisibleShown = scene && scene->isInvisibleTextShown();
        const QRectF exposed = option ? option->exposedRect : QRectF();
        const qreal strokeMargin = 2.0 * pixelSize;
        for (size_t glyphIndex = 0; glyphIndex < m_text->glyphs.size(); ++glyphIndex)
        {
            const PDFContentDisplayGlyph& glyph = m_text->glyphs[glyphIndex];
            if (glyph.run >= m_text->runs.size())
            {
                continue;
            }
            if (!exposed.isNull() && glyphIndex < m_glyphBoxes.size() && !m_glyphBoxes[glyphIndex].adjusted(-strokeMargin, -strokeMargin, strokeMargin, strokeMargin).intersects(exposed))
            {
                continue;
            }
            const PDFContentDisplayTextRun& run = m_text->runs[glyph.run];
            if (run.isInvisible && !isInvisibleShown)
            {
                continue;
            }
            const PDFContentDisplayState& state = run.state;
            QColor fill = state.fillColor.kind == PDFContentDisplayColor::Kind::Color && state.fillColor.color.isValid() ? state.fillColor.color : QColor(128, 128, 128);
            fill.setAlphaF(run.isInvisible ? 0.35 : float(std::clamp(state.alphaFilling, 0.0, 1.0)));
            ++m_glyphFillCount;
            if (glyph.outline && glyphIndex < m_glyphPaths.size())
            {
                // R10-12: the path made once per version of the container (refresh)
                const QPainterPath& path = m_glyphPaths[glyphIndex];
                const TextRenderingMode mode = run.isType3 ? TextRenderingMode::Fill : state.textRenderingMode;
                if (isTextRenderingModeFilled(mode) || run.isInvisible)
                {
                    painter->fillPath(path, fill);
                }
                if (isTextRenderingModeStroked(mode) && !run.isInvisible)
                {
                    QColor stroke = state.strokeColor.kind == PDFContentDisplayColor::Kind::Color && state.strokeColor.color.isValid() ? state.strokeColor.color : QColor(128, 128, 128);
                    stroke.setAlphaF(float(std::clamp(state.alphaStroking, 0.0, 1.0)));
                    QPen pen(stroke);
                    pen.setCosmetic(true);
                    pen.setWidthF(1.0);
                    painter->strokePath(path, pen);
                }
            }
            else if (!glyph.cell.isEmpty())
            {
                fill.setAlphaF(0.25);
                QPainterPath cell;
                cell.addPolygon(glyph.matrix.map(QPolygonF(glyph.cell)));
                cell.closeSubpath();
                painter->fillPath(cell, fill);
            }
        }
    }

    // The frame of the object (1.5 px, 4 px outside of the lines) and the boxes of the other lines (frame -text-caret)
    const size_t caretLine = model.getLines().empty() ? size_t(-1) : model.getLineOfPosition(editor->getCaret());
    painter->setBrush(Qt::NoBrush);
    painter->setPen(H::getAccentPen(1.5));
    const qreal outside = 4.0 * pixelSize;
    painter->drawRect(m_objectBox.adjusted(-outside, -outside, outside, outside));

    // The side handles of the width of a wrapped text (7 x 7 px, bg/surface, 1.5 px of the accent; frames -text-new-box,
    // -text-wrap) and the width dragged now as a label at the trailing edge
    const std::optional<QPointF> trailingHandle = getWidthHandle();
    const std::optional<QPointF> leadingHandle = getLeadingWidthHandle();
    if (trailingHandle && leadingHandle)
    {
        const qreal half = 3.5 * pixelSize;
        PDFPainterStateGuard handleGuard(painter);
        painter->setBrush(H::getThemeColor(PDFThemeColors::BgSurface));
        painter->setPen(H::getAccentPen(1.5));
        painter->drawRect(QRectF(leadingHandle->x() - half, leadingHandle->y() - half, 2.0 * half, 2.0 * half));
        painter->drawRect(QRectF(trailingHandle->x() - half, trailingHandle->y() - half, 2.0 * half, 2.0 * half));
        QTransform blockToScene;
        qreal scale = 1.0;
        qreal middle = 0.0;
        if (m_draggedWidth && getBlockSpace(&blockToScene, &scale, &middle))
        {
            // The label at the trailing edge of the dragged block (the leading handle keeps that edge)
            const qreal trailingX = m_isLeadingDrag ? m_widthDragStartWidth : *m_draggedWidth;
            const QPointF anchor = painter->worldTransform().map(blockToScene.map(QPointF(trailingX, middle)));
            H::drawLabel(painter, anchor + QPointF(40.0, 0.0), tr("Width %1 pt").arg(PDFAppEditContentCardTools::formatReal(*m_draggedWidth, 0)), PDFThemeColors::BgAccent, std::nullopt, PDFThemeColors::IconOnAccent);
        }
    }
    {
        PDFPainterStateGuard lineGuard(painter);
        painter->setOpacity(0.45);
        painter->setPen(H::getAccentPen(1.0));
        for (size_t i = 0; i < m_lineBoxes.size(); ++i)
        {
            if (i != caretLine)
            {
                painter->drawPolygon(m_lineBoxes[i]);
            }
        }
    }

    // The marks of the typed characters: a fallback glyph underlined in amber, a glyph without a font as an empty red box,
    // each with its label (frames -text-fallback, -text-missing-glyph). R10-4: a loop over the marks themselves (sorted
    // positions, each once; a glyph without a font wins), never over the items times the marks
    bool isFallbackLabeled = false;
    bool isWithoutFontLabeled = false;
    const std::vector<size_t>& fallbackMarks = editor->getFallbackItems();
    const std::vector<size_t>& withoutFontMarks = editor->getWithoutFontItems();
    size_t fallbackIndex = 0;
    size_t withoutFontIndex = 0;
    while (fallbackIndex < fallbackMarks.size() || withoutFontIndex < withoutFontMarks.size())
    {
        // The next mark of the two sorted lists
        const bool isWithoutFont = withoutFontIndex < withoutFontMarks.size() && (fallbackIndex >= fallbackMarks.size() || withoutFontMarks[withoutFontIndex] <= fallbackMarks[fallbackIndex]);
        const size_t i = isWithoutFont ? withoutFontMarks[withoutFontIndex] : fallbackMarks[fallbackIndex];
        if (isWithoutFont)
        {
            ++withoutFontIndex;
            if (fallbackIndex < fallbackMarks.size() && fallbackMarks[fallbackIndex] == i)
            {
                ++fallbackIndex;
            }
        }
        else
        {
            ++fallbackIndex;
        }
        if (i >= model.getItemCount())
        {
            continue;
        }
        const QPolygonF quad = matrix.map(model.getItemQuad(i));
        const QRectF box = quad.boundingRect();
        const QPointF labelAnchor = painter->worldTransform().map(QPointF(box.center().x(), box.bottom()));
        if (isWithoutFont)
        {
            QPen pen(H::getThemeColor(PDFThemeColors::AccentRedIcon));
            pen.setCosmetic(true);
            pen.setWidthF(1.5);
            painter->setPen(pen);
            painter->setBrush(Qt::NoBrush);
            painter->drawPolygon(quad);
            if (!isWithoutFontLabeled)
            {
                H::drawLabel(painter, labelAnchor - QPointF(0.0, 13.0), tr("No font"), PDFThemeColors::AccentRedBg, PDFThemeColors::AccentRedBorder, PDFThemeColors::TextPrimary);
                isWithoutFontLabeled = true;
            }
        }
        else
        {
            const QPointF left = painter->worldTransform().map(quad.at(0));
            const QPointF right = painter->worldTransform().map(quad.at(1));
            {
                PDFPainterStateGuard barGuard(painter);
                painter->setWorldTransform(QTransform());
                QPen pen(H::getThemeColor(PDFThemeColors::AccentAmberIcon));
                pen.setWidthF(2.0);
                pen.setCapStyle(Qt::FlatCap);
                painter->setPen(pen);
                painter->drawLine(left + QPointF(0.0, 2.0), right + QPointF(0.0, 2.0));
            }
            if (!isFallbackLabeled)
            {
                H::drawLabel(painter, labelAnchor - QPointF(0.0, 10.0), tr("Fallback font"), PDFThemeColors::AccentAmberBg, PDFThemeColors::AccentAmberBorder, PDFThemeColors::TextPrimary);
                isFallbackLabeled = true;
            }
        }
    }

    // The selected characters (bg/accent at 25 %), or the one selected glyph without a Unicode value (frame -text-no-unicode)
    const auto [first, count] = editor->getSelection();
    if (count > 0)
    {
        if (const std::optional<size_t> glyph = editor->getSelectedGlyphWithoutUnicode())
        {
            const QPolygonF quad = matrix.map(model.getItemQuad(*glyph));
            QColor fill = accent;
            fill.setAlphaF(0.18f);
            painter->setPen(H::getAccentPen(2.0));
            painter->setBrush(fill);
            painter->drawPolygon(quad);
            const QRectF box = quad.boundingRect();
            const QPointF anchor = painter->worldTransform().map(QPointF(box.center().x(), box.top()));
            const QPointF anchorTop = painter->worldTransform().map(QPointF(box.center().x(), box.bottom()));
            const QPointF labelAnchor(anchor.x(), std::min(anchor.y(), anchorTop.y()) - 10.0);
            H::drawLabel(painter, labelAnchor, tr("Glyph %1 · no Unicode value").arg(model.getItems()[*glyph].cid), PDFThemeColors::BgAccent, std::nullopt, PDFThemeColors::IconOnAccent);
        }
        else
        {
            QColor fill = accent;
            fill.setAlphaF(0.25f);
            painter->setPen(Qt::NoPen);
            painter->setBrush(fill);
            for (size_t i = first; i < first + count && i < model.getItemCount(); ++i)
            {
                painter->drawPolygon(matrix.map(model.getItemQuad(i)));
            }
        }
    }
    else
    {
        // The caret (2 px of bg/accent, 3 px over the cell of the glyphs at both ends)
        const QLineF caret = editor->getCaretLine();
        if (!caret.isNull())
        {
            QLineF longer = caret;
            const qreal length = caret.length();
            if (length > 0.0)
            {
                const QPointF direction = (caret.p2() - caret.p1()) / length;
                longer = QLineF(caret.p1() - direction * 3.0 * pixelSize, caret.p2() + direction * 3.0 * pixelSize);
            }
            if (editor->isCaretVisible())
            {
                // The blink (R10 item 18): hidden for a half of the period of QStyleHints::cursorFlashTime
                QPen pen(accent);
                pen.setCosmetic(true);
                pen.setWidthF(2.0);
                pen.setCapStyle(Qt::FlatCap);
                painter->setPen(pen);
                painter->drawLine(longer);
            }

            // The text of the input method, which is not committed yet: drawn underlined at the caret, never in the model
            const QString& preedit = editor->getPreedit();
            if (!preedit.isEmpty())
            {
                const QPointF bottom = painter->worldTransform().map(caret.p1());
                const QPointF top = painter->worldTransform().map(caret.p2());
                const qreal height = std::max<qreal>(QLineF(bottom, top).length(), 8.0);
                PDFPainterStateGuard preeditGuard(painter);
                painter->setWorldTransform(QTransform());
                QFont font = PDFThemeFonts::getFont(QFont::Normal, std::max(8, int(height * 0.8)));
                font.setUnderline(true);
                painter->setFont(font);
                painter->setPen(H::getThemeColor(PDFThemeColors::TextPrimary));
                const QFontMetricsF metrics(font);
                const qreal baseline = std::max(bottom.y(), top.y()) - height * 0.2;
                const QRectF background(bottom.x(), baseline - metrics.ascent(), metrics.horizontalAdvance(preedit), metrics.height());
                painter->fillRect(background, H::getThemeColor(PDFThemeColors::BgSurface));
                painter->drawText(QPointF(bottom.x(), baseline), preedit);
            }
        }
    }
}

QVariant PDFAppEditContentTextEditItem::inputMethodQuery(Qt::InputMethodQuery query) const
{
    switch (query)
    {
        case Qt::ImEnabled:
            return true;

        case Qt::ImCursorRectangle:
        case Qt::ImAnchorRectangle:
            return getCaretRectangle();

        case Qt::ImHints:
            return int(Qt::ImhMultiLine);

        case Qt::ImCursorPosition:
        {
            const PDFAppEditContentTextEditor* editor = getEditor();
            return editor ? int(editor->getCaret()) : 0;
        }

        default:
            break;
    }
    return PDFAppEditContentTypingItem::inputMethodQuery(query);
}

bool PDFAppEditContentTextEditItem::isTypingHit(const QPointF& scenePoint) const
{
    // The frame of the object (4 px outside of its lines, as it is drawn) belongs to the text
    if (!isVisible() || m_objectBox.isNull())
    {
        return false;
    }
    const PDFAppEditContentScene* scene = dynamic_cast<const PDFAppEditContentScene*>(this->scene());
    const qreal pixelSize = scene ? scene->getPixelSize() : 1.0;
    const qreal outside = 4.0 * pixelSize;
    for (const std::optional<QPointF>& handle : { getWidthHandle(), getLeadingWidthHandle() })
    {
        // The handles of the width reach out of the frame
        if (handle && QLineF(*handle, scenePoint).length() <= 6.0 * pixelSize)
        {
            return true;
        }
    }
    return m_objectBox.adjusted(-outside, -outside, outside, outside).contains(scenePoint);
}

void PDFAppEditContentTextEditItem::typingMousePress(QMouseEvent* event, const QPointF& scenePoint)
{
    PDFAppEditContentTextEditor* editor = getEditor();
    if (!editor)
    {
        return;
    }

    if (event->button() == Qt::RightButton)
    {
        // A right click outside of the selected characters moves the caret; the menu comes with the context menu event
        const auto [first, count] = editor->getSelection();
        bool isInside = false;
        bool isInvertible = false;
        const QTransform inverse = editor->getTextMatrix().inverted(&isInvertible);
        if (isInvertible && count > 0)
        {
            const std::optional<size_t> item = editor->getModel().getItemAt(inverse.map(scenePoint));
            isInside = item && *item >= first && *item < first + count;
        }
        if (!isInside)
        {
            editor->setCaretAt(scenePoint, false);
        }
        return;
    }

    if (event->button() != Qt::LeftButton)
    {
        return;
    }

    // The handles of the width of a wrapped text: a drag changes the width of the block (zadani_gui.md 4.17, "Zalamování");
    // the leading one keeps the trailing edge in place; the pointer in the space of the text (R10 item 16)
    const PDFAppEditContentScene* scene = dynamic_cast<const PDFAppEditContentScene*>(this->scene());
    const qreal pixelSize = scene ? scene->getPixelSize() : 1.0;
    const std::optional<QPointF> trailingHandle = getWidthHandle();
    const std::optional<QPointF> leadingHandle = getLeadingWidthHandle();
    const bool isTrailing = trailingHandle && QLineF(*trailingHandle, scenePoint).length() <= 6.0 * pixelSize;
    const bool isLeading = !isTrailing && leadingHandle && QLineF(*leadingHandle, scenePoint).length() <= 6.0 * pixelSize;
    const std::optional<qreal> blockX = getBlockX(scenePoint);
    if ((isTrailing || isLeading) && blockX)
    {
        m_isWidthDragging = true;
        m_isLeadingDrag = isLeading;
        m_widthDragStart = *blockX;
        m_widthDragStartWidth = editor->getWrap(editor->getTextNode()).width;
        m_draggedWidth = m_widthDragStartWidth;
        update();
        return;
    }

    // A press right after a double click is a triple click: the line (zadani_gui.md 4.17)
    const qint64 timestamp = qint64(event->timestamp());
    const bool isTripleClick = m_lastDoubleClick != 0 && timestamp - m_lastDoubleClick <= qint64(QApplication::doubleClickInterval());
    m_lastDoubleClick = 0;
    m_isDragging = true;
    if (isTripleClick)
    {
        m_isDragging = false;
        editor->selectLineAt(scenePoint);
        return;
    }
    editor->setCaretAt(scenePoint, event->modifiers().testFlag(Qt::ShiftModifier));
}

void PDFAppEditContentTextEditItem::typingMouseMove(QMouseEvent* event, const QPointF& scenePoint)
{
    PDFAppEditContentTextEditor* editor = getEditor();
    if (m_isWidthDragging)
    {
        // The width along the base line of the text: the move of the pointer along it (at least one point); the leading
        // handle moves the other way
        if (const std::optional<qreal> blockX = getBlockX(scenePoint))
        {
            const PDFReal delta = *blockX - m_widthDragStart;
            m_draggedWidth = std::max<PDFReal>(1.0, m_isLeadingDrag ? m_widthDragStartWidth - delta : m_widthDragStartWidth + delta);
        }
        update();
        return;
    }
    if (editor && m_isDragging && event->buttons().testFlag(Qt::LeftButton))
    {
        editor->setCaretAt(scenePoint, true);
    }
}

void PDFAppEditContentTextEditItem::typingMouseRelease(QMouseEvent* event, const QPointF& scenePoint)
{
    Q_UNUSED(event);
    m_isDragging = false;
    if (!m_isWidthDragging)
    {
        return;
    }

    // One undo step of the new width (the text is laid out again by it; the leading handle moves the text first, so its
    // trailing edge stays); the last call: the controller runs the commands
    m_isWidthDragging = false;
    const bool isLeading = std::exchange(m_isLeadingDrag, false);
    const std::optional<qreal> blockX = getBlockX(scenePoint);
    const PDFReal delta = blockX ? *blockX - m_widthDragStart : 0.0;
    const PDFReal startWidth = m_widthDragStartWidth;
    const PDFReal width = std::max<PDFReal>(1.0, isLeading ? startWidth - delta : startWidth + delta);
    m_draggedWidth = std::nullopt;
    update();
    PDFAppEditContentTextEditor* editor = getEditor();
    if (editor && editor->getWrap(editor->getTextNode()).isEnabled && std::abs(width - startWidth) > 1e-6)
    {
        editor->setBlockWidth(width, isLeading ? startWidth - width : 0.0);
    }
}

void PDFAppEditContentTextEditItem::typingMouseDoubleClick(QMouseEvent* event, const QPointF& scenePoint)
{
    m_isDragging = false;
    m_lastDoubleClick = qint64(event->timestamp());
    if (m_lastDoubleClick == 0)
    {
        m_lastDoubleClick = 1;
    }
    if (PDFAppEditContentTextEditor* editor = getEditor())
    {
        editor->selectWordAt(scenePoint);
    }
}

void PDFAppEditContentTextEditItem::typingStarted(const PDFContentNodeReference& textObject)
{
    Q_UNUSED(textObject);
    refresh();
}

void PDFAppEditContentTextEditItem::typingStopped()
{
    m_isDragging = false;
    m_isWidthDragging = false;
    m_draggedWidth = std::nullopt;
    m_lastDoubleClick = 0;
    m_isLeadingDrag = false;
    prepareGeometryChange();
    m_text.reset();
    m_glyphPaths.clear();
    m_textNode = PDFContentNodeReference();
    m_textVersion = 0;
    m_linesBox = QRectF();
    m_lineBoxes.clear();
    m_objectBox = QRectF();
    m_boundingRect = QRectF();
    retireChildren();
}

void PDFAppEditContentTextEditItem::typingContentChanged(const PDFContentChange& change)
{
    Q_UNUSED(change);
    refresh();
}

void PDFAppEditContentTextEditItem::keyPressEvent(QKeyEvent* event)
{
    // The last call: the controller may run the commands of typing
    PDFAppEditContentTextEditor* editor = getEditor();
    if (editor && editor->keyPress(event))
    {
        event->accept();
        return;
    }
    event->ignore();
}

void PDFAppEditContentTextEditItem::keyReleaseEvent(QKeyEvent* event)
{
    event->accept();
}

void PDFAppEditContentTextEditItem::inputMethodEvent(QInputMethodEvent* event)
{
    event->accept();
    if (PDFAppEditContentTextEditor* editor = getEditor())
    {
        editor->inputMethod(event);
    }
}

// ---------------------------------------------------------------- entries

/// The service TEXT_EDITOR: the controller of typing lives as long as the tool
class PDFAppEditContentTextEditorEntry : public PDFAppEditContentServiceEntry
{
public:
    virtual QString getId() const override { return QString::fromLatin1(PDFAppEditContentServiceIds::TEXT_EDITOR); }
    virtual QObject* createService(PDFAppEditContentContext* context, QObject* parent) const override { return new PDFAppEditContentTextEditor(context, parent); }
};

/// The typing item: an overlay of the layer of the tool preview (the scene takes it as its typing item)
class PDFAppEditContentTextEditOverlayEntry : public PDFAppEditContentOverlayEntry
{
public:
    virtual QString getId() const override { return QStringLiteral("text-edit"); }
    virtual PDFAppEditContentSceneLayer getLayer() const override { return PDFAppEditContentSceneLayer::ToolPreview; }
    virtual QGraphicsItem* createOverlay(PDFAppEditContentContext* context, PDFAppEditContentScene* scene) const override
    {
        Q_UNUSED(scene);
        return new PDFAppEditContentTextEditItem(context);
    }
};

void PDFAppEditContentTextEdit::registerParts(PDFAppEditContentRegistry* registry)
{
    registry->addService(std::make_unique<PDFAppEditContentTextEditorEntry>());
    registry->addOverlay(std::make_unique<PDFAppEditContentTextEditOverlayEntry>());
}

}   // namespace pdf

#include "moc_pdfappeditcontenttextedit.cpp"
