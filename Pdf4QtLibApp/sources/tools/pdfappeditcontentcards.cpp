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

#include "pdfappeditcontentcards.h"

#include "pdfappeditcontentaccessibility.h"
#include "pdfappeditcontentcards_groups.h"
#include "pdfappeditcontentcontext.h"
#include "pdfappeditcontentfind.h"
#include "pdfappeditcontentpanels_objects.h"
#include "pdfappeditcontentregistry.h"
#include "pdfappeditcontentselection.h"
#include "pdfappeditcontenttextedit.h"
#include "pdfappeditcontenttools.h"
#include "pdfappeditcontenttools_image.h"
#include "pdfappeditcontenttools_shading.h"
#include "pdfappeditcontenttools_text.h"
#include "pdfapplocale.h"
#include "pdfcatalog.h"
#include "pdfcomponentsections.h"
#include "pdfcontentarrange.h"
#include "pdfcontentcommands_groups.h"
#include "pdfcontentcommands_shapes.h"
#include "pdfcontentcommands_text.h"
#include "pdfcontenteditsession.h"
#include "pdfcontentgroups.h"
#include "pdfcontenttextlayout.h"
#include "pdfdocument.h"
#include "pdffluentwidgets.h"

#include <QApplication>
#include <QCheckBox>
#include <QColor>
#include <QHBoxLayout>
#include <QLineF>
#include <QPushButton>
#include <QVBoxLayout>
#include <QtGlobal>

#include <algorithm>
#include <cmath>
#include <set>

namespace pdf
{

// Edit Content, stage E1, package P13. The base of the cards, the stack and the cards Selection, Locked object,
// Annotations and fields, Preview (zadani_gui.md 4.19; the frames edit-content-v2, -nothing-selected, -locked-click,
// -multi-selected, -annotations-underlay, -preview). Texts are those of the frames.

// ---------------------------------------------------------------- PDFAppEditContentCardTools

std::vector<PDFAppEditContentCardTools::SelectedNode> PDFAppEditContentCardTools::getSelectedNodes(const PDFAppEditContentContext* context, bool* isTruncated)
{
    std::vector<SelectedNode> result;
    if (isTruncated)
    {
        *isTruncated = false;
    }

    if (!context)
    {
        return result;
    }

    const PDFContentContainerPointer container = context->getContainer();
    const PDFAppEditContentSelection* selection = context->getSelection();
    if (!container || !selection)
    {
        return result;
    }

    // Bound: at most MAXIMUM_INSPECTED_NODES selected nodes are read
    for (const PDFContentNodeReference& reference : selection->getNodes())
    {
        if (result.size() >= MAXIMUM_INSPECTED_NODES)
        {
            if (isTruncated)
            {
                *isTruncated = true;
            }
            break;
        }

        if (reference.container != container->getKey())
        {
            continue;
        }

        PDFContentNodePointer node = container->getNode(reference.node);
        if (node)
        {
            result.push_back(SelectedNode{ reference, std::move(node) });
        }
    }

    return result;
}

std::vector<PDFAppEditContentCardTools::SelectedNode> PDFAppEditContentCardTools::getInspectedNodes(const PDFAppEditContentContext* context, bool* isTruncated, bool* isChangeable)
{
    if (isTruncated)
    {
        *isTruncated = false;
    }
    if (isChangeable)
    {
        *isChangeable = false;
    }

    const PDFContentContainerPointer container = context ? context->getContainer() : nullptr;
    if (!container)
    {
        return { };
    }

    // The changeable nodes (the nodes a command changes); bound: MAXIMUM_INSPECTED_NODES of them are read
    std::vector<SelectedNode> result;
    for (const PDFContentNodeReference& reference : context->getChangeableSelection())
    {
        if (result.size() >= MAXIMUM_INSPECTED_NODES)
        {
            if (isTruncated)
            {
                *isTruncated = true;
            }
            break;
        }

        PDFContentNodePointer node = container->getNode(reference.node);
        if (node)
        {
            result.push_back(SelectedNode{ reference, std::move(node) });
        }
    }

    if (!result.empty())
    {
        if (isChangeable)
        {
            *isChangeable = true;
        }
        return result;
    }

    // Only locked (or opaque) objects are selected: their values are shown read only
    return getSelectedNodes(context, isTruncated);
}

std::vector<PDFAppEditContentCardTools::SelectedNode> PDFAppEditContentCardTools::getCommandNodes(const PDFAppEditContentContext* context)
{
    std::vector<SelectedNode> result;
    const PDFContentContainerPointer container = context ? context->getContainer() : nullptr;
    if (!container)
    {
        return result;
    }

    // The whole changeable selection (R7-1: a command is never cut by the bound of what a card shows)
    const std::vector<PDFContentNodeReference> references = context->getChangeableSelection();
    result.reserve(references.size());
    for (const PDFContentNodeReference& reference : references)
    {
        PDFContentNodePointer node = container->getNode(reference.node);
        if (node)
        {
            result.push_back(SelectedNode{ reference, std::move(node) });
        }
    }
    return result;
}

std::vector<PDFContentNodeReference> PDFAppEditContentCardTools::getReferences(const std::vector<SelectedNode>& nodes)
{
    std::vector<PDFContentNodeReference> references;
    references.reserve(nodes.size());
    for (const SelectedNode& node : nodes)
    {
        references.push_back(node.reference);
    }
    return references;
}

std::vector<PDFAppEditContentCardTools::SelectedNode> PDFAppEditContentCardTools::getAppearanceObjects(const PDFContentContainer& container, const std::vector<SelectedNode>& nodes)
{
    // A walk over the trees of the nodes: one visited set (a node selected together with its group is taken once), a
    // depth limit; every node of the container is visited once at most
    std::vector<SelectedNode> objects;
    std::set<quint64> visited;
    std::vector<std::pair<const PDFContentNode*, int>> stack;
    const int maximumDepth = PDFContentContainer::MAXIMUM_DEPTH + 2;

    for (const SelectedNode& selected : nodes)
    {
        stack.emplace_back(selected.node.get(), 0);
        while (!stack.empty())
        {
            const auto [node, depth] = stack.back();
            stack.pop_back();

            if (!visited.insert(node->getId().value).second)
            {
                continue;
            }

            switch (node->getKind())
            {
                case PDFContentNodeKind::Path:
                    if (!node->getData().paint.isClippingPath())
                    {
                        objects.push_back(SelectedNode{ PDFContentNodeReference{ selected.reference.container, node->getId() }, container.getNode(node->getId()) });
                    }
                    break;

                case PDFContentNodeKind::TextObject:
                    objects.push_back(SelectedNode{ PDFContentNodeReference{ selected.reference.container, node->getId() }, container.getNode(node->getId()) });
                    break;

                case PDFContentNodeKind::Group:
                case PDFContentNodeKind::MarkedContent:
                {
                    if (depth >= maximumDepth)
                    {
                        break;
                    }
                    const std::vector<PDFContentNodePointer>& children = node->getChildren();
                    for (auto it = children.crbegin(); it != children.crend(); ++it)
                    {
                        stack.emplace_back(it->get(), depth + 1);
                    }
                    break;
                }

                default:
                    break;
            }
        }
    }

    return objects;
}

std::vector<PDFContentNodePointer> PDFAppEditContentCardTools::getLeaves(const PDFContentContainer& container,
                                                                        const std::vector<SelectedNode>& nodes,
                                                                        bool (*isKind)(const PDFContentNode& node),
                                                                        bool* isTruncated,
                                                                        size_t maximumVisits)
{
    std::vector<PDFContentNodePointer> leaves;
    if (isTruncated)
    {
        *isTruncated = false;
    }

    // A walk over the trees of the selected nodes: one visited set (a node selected together with its group is
    // visited once), a depth limit and a limit of the visits (maximumVisits)
    std::set<quint64> visited;
    std::vector<std::pair<const PDFContentNode*, int>> stack;
    size_t visits = 0;
    const int maximumDepth = PDFContentContainer::MAXIMUM_DEPTH + 2;

    for (const SelectedNode& selected : nodes)
    {
        stack.emplace_back(selected.node.get(), 0);
        while (!stack.empty())
        {
            const auto [node, depth] = stack.back();
            stack.pop_back();

            if (!visited.insert(node->getId().value).second)
            {
                continue;
            }

            if (++visits > maximumVisits)
            {
                if (isTruncated)
                {
                    *isTruncated = true;
                }
                return leaves;
            }

            if (PDFContentNode::isLeafKind(node->getKind()))
            {
                if (isKind(*node))
                {
                    leaves.push_back(container.getNode(node->getId()));
                }
                continue;
            }

            if (depth >= maximumDepth)
            {
                if (isTruncated)
                {
                    *isTruncated = true;
                }
                continue;
            }

            const std::vector<PDFContentNodePointer>& children = node->getChildren();
            for (auto it = children.crbegin(); it != children.crend(); ++it)
            {
                stack.emplace_back(it->get(), depth + 1);
            }
        }
    }

    return leaves;
}

bool PDFAppEditContentCardTools::isPaintedLeaf(const PDFContentNode& node)
{
    switch (node.getKind())
    {
        case PDFContentNodeKind::Path:
            // A path painted by f / S / B, and one switched off ("n" without a clip): it can be painted again
            return !node.getData().paint.isClippingPath();

        case PDFContentNodeKind::TextShow:
            return true;

        default:
            return false;
    }
}

bool PDFAppEditContentCardTools::isDrawingLeaf(const PDFContentNode& node)
{
    switch (node.getKind())
    {
        case PDFContentNodeKind::Path:
            return !node.getData().paint.isClippingPath();

        case PDFContentNodeKind::TextShow:
        case PDFContentNodeKind::Image:
        case PDFContentNodeKind::FormUse:
        case PDFContentNodeKind::Shading:
            return true;

        default:
            return false;
    }
}

PDFContentDisplayContext PDFAppEditContentCardTools::getDisplayContext(const PDFAppEditContentContext* context)
{
    PDFContentDisplayContext displayContext;
    if (context && context->getSession())
    {
        displayContext.document = context->getSession()->getDocument();

        // The cards and the typing item live in the thread of the session: the boxes of the glyphs of the fallback
        // fonts are those of their outlines, as the canvas draws them
        displayContext.fontProvider = context->getSession()->getFontProvider();
    }
    return displayContext;
}

QString PDFAppEditContentCardTools::getKindTitle(const PDFContentNode& node, const PDFDocument* document)
{
    switch (node.getKind())
    {
        case PDFContentNodeKind::Root:
            return tr("Page content");

        case PDFContentNodeKind::TextShow:
            return tr("Text");

        case PDFContentNodeKind::StateRun:
            return tr("Graphics state");

        default:
            // The kind of the row of the tab Objects (R7-10: a clipping group, a layer, a tagged content by the rules of
            // the tree)
            return PDFAppEditContentObjectsModel::getKindText(node, document);
    }
}

QTransform PDFAppEditContentCardTools::getDisplayedPageMatrix(const PDFAppEditContentContext* context)
{
    const PDFDocument* document = context && context->getSession() ? context->getSession()->getDocument() : nullptr;
    const PDFInteger pageIndex = context ? context->getPageIndex() : -1;
    if (!document || pageIndex < 0 || pageIndex >= PDFInteger(document->getCatalog()->getPageCount()))
    {
        return QTransform();
    }
    return PDFContentArrange::getDisplayedPageMatrix(document->getCatalog()->getPage(size_t(pageIndex))->getPageRotation());
}

std::optional<QTransform> PDFAppEditContentCardTools::getContainerToDisplayed(const PDFAppEditContentContext* context)
{
    const PDFContentContainerPointer container = context ? context->getContainer() : nullptr;
    if (!container)
    {
        return std::nullopt;
    }

    const std::optional<QTransform> containerToPage = PDFAppEditContentGeometryHelper::getContainerToPageMatrix(*context->getSession(), container->getKey(), context->getIsolationPath());
    if (!containerToPage)
    {
        return std::nullopt;
    }
    return *containerToPage * getDisplayedPageMatrix(context);
}

std::optional<QTransform> PDFAppEditContentCardTools::getLeafMatrix(const PDFContentContainer& container, const PDFContentNode& leaf, const PDFContentDisplayContext& displayContext)
{
    // A text object: the matrix of its first show (bounded: one visit per node of the text object)
    const PDFContentNode* node = &leaf;
    if (leaf.getKind() == PDFContentNodeKind::TextObject)
    {
        std::vector<const PDFContentNode*> stack = { &leaf };
        const PDFContentNode* show = nullptr;
        while (!stack.empty() && !show)
        {
            const PDFContentNode* current = stack.back();
            stack.pop_back();
            if (current->getKind() == PDFContentNodeKind::TextShow)
            {
                show = current;
                break;
            }
            const std::vector<PDFContentNodePointer>& children = current->getChildren();
            for (auto it = children.crbegin(); it != children.crend(); ++it)
            {
                stack.push_back(it->get());
            }
        }
        if (show)
        {
            node = show;
        }
    }

    const std::optional<PDFContentDisplayState> state = PDFContentDisplay::getDisplayState(container, node->getId(), displayContext);
    if (!state)
    {
        return std::nullopt;
    }

    if (node->getKind() != PDFContentNodeKind::TextShow)
    {
        return state->matrix;
    }

    // The text space of the first glyph: Tm x (the override and the CTM), as PDFContentDisplay::getText lays it out
    for (const PDFContentTextItem& item : node->getData().textItems)
    {
        if (item.kind == PDFContentTextItem::Kind::Glyph)
        {
            return item.textMatrix * state->matrix;
        }
    }
    return state->matrix;
}

bool PDFAppEditContentCardTools::isSelectionStateShown(const PDFAppEditContentContext* context)
{
    return context && !context->isPreviewActive() && !context->isCardRequested(QLatin1String(PDFAppEditContentCardIds::KEYBOARD));
}

QRectF PDFAppEditContentCardTools::getPageBox(const PDFAppEditContentContext* context)
{
    if (!context || !context->getSession() || context->getPageIndex() < 0)
    {
        return QRectF();
    }

    const PDFDocument* document = context->getSession()->getDocument();
    if (!document || context->getPageIndex() >= PDFInteger(document->getCatalog()->getPageCount()))
    {
        return QRectF();
    }

    return document->getCatalog()->getPage(size_t(context->getPageIndex()))->getCropBox();
}

double PDFAppEditContentCardTools::getUnitFactor(const PDFAppEditContentContext* context)
{
    const QString unit = context && context->getOptions() ? context->getOptions()->getValue(QLatin1String(PDFAppEditContentOptions::UNITS)).toString() : QString();
    if (unit == QLatin1String("mm"))
    {
        return 72.0 / 25.4;
    }
    if (unit == QLatin1String("in"))
    {
        return 72.0;
    }
    return 1.0;
}

QString PDFAppEditContentCardTools::getUnitSuffix(const PDFAppEditContentContext* context)
{
    const QString unit = context && context->getOptions() ? context->getOptions()->getValue(QLatin1String(PDFAppEditContentOptions::UNITS)).toString() : QString();
    if (unit == QLatin1String("mm"))
    {
        return tr("mm");
    }
    if (unit == QLatin1String("in"))
    {
        return tr("in");
    }
    return tr("pt");
}

QString PDFAppEditContentCardTools::formatReal(double value, int decimals)
{
    if (!std::isfinite(value))
    {
        return QString();
    }

    // Negative zero after the rounding is written as zero
    const double factor = std::pow(10.0, decimals);
    double rounded = std::round(value * factor) / factor;
    if (rounded == 0.0)
    {
        rounded = 0.0;
    }

    QString text = PDFAppLocale::getUiLocale().toString(rounded, 'f', decimals);
    const QString decimalPoint = PDFAppLocale::getUiLocale().decimalPoint();
    if (decimals > 0 && text.contains(decimalPoint))
    {
        while (text.endsWith(QLatin1Char('0')))
        {
            text.chop(1);
        }
        if (text.endsWith(decimalPoint))
        {
            text.chop(decimalPoint.size());
        }
    }
    return text;
}

PDFLabel* PDFAppEditContentCardTools::createLabel(const QString& text, PDFThemeFonts::Role role, PDFThemeColors::Color color, QWidget* parent)
{
    PDFLabel* label = new PDFLabel(text, role, color, parent);
    label->setWordWrap(true);
    return label;
}

PDFLabel* PDFAppEditContentCardTools::createNote(const QString& text, QWidget* parent)
{
    return createLabel(text, PDFThemeFonts::Role::CaptionRegular, PDFThemeColors::TextTertiary, parent);
}

QWidget* PDFAppEditContentCardTools::createFieldRow(const QString& label, QWidget* field, QWidget* parent, int fieldWidth)
{
    QWidget* row = new QWidget(parent);
    QHBoxLayout* layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(10);
    PDFLabel* text = new PDFLabel(label, PDFThemeFonts::Role::Small, PDFThemeColors::TextSecondary, row);
    text->setBuddy(field);
    layout->addWidget(text, 1);
    field->setParent(row);
    if (fieldWidth > 0)
    {
        field->setFixedWidth(fieldWidth);
    }
    layout->addWidget(field);
    if (field->accessibleName().isEmpty())
    {
        field->setAccessibleName(label);
    }
    return row;
}

QWidget* PDFAppEditContentCardTools::createColumn(QWidget* parent, QVBoxLayout** layout)
{
    QWidget* column = new QWidget(parent);
    QVBoxLayout* columnLayout = new QVBoxLayout(column);
    columnLayout->setContentsMargins(0, 0, 0, 0);
    columnLayout->setSpacing(8);
    if (layout)
    {
        *layout = columnLayout;
    }
    return column;
}

// ---------------------------------------------------------------- PDFAppEditContentCard

PDFAppEditContentCard::PDFAppEditContentCard(PDFAppEditContentContext* context, const QString& cardId, QWidget* parent) :
    BaseClass(parent),
    PDFRetirable(this),
    m_context(context),
    m_cardId(cardId)
{
    m_layout = new QVBoxLayout(this);
    m_layout->setContentsMargins(0, 0, 0, 0);
    m_layout->setSpacing(SECTION_GAP);

    if (context)
    {
        // The context lives longer than the card (a part): the connections are cut by the retire of the card
        PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::pendingEditsCommitRequested, this, &PDFAppEditContentCard::onPendingEditsCommitRequested);
        PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::pendingEditsDiscardRequested, this, &PDFAppEditContentCard::onPendingEditsDiscardRequested);
    }
}

PDFAppEditContentCard::~PDFAppEditContentCard() = default;

void PDFAppEditContentCard::commitPendingEdit()
{
    // The default: a card without fields has nothing to commit
}

void PDFAppEditContentCard::discardPendingEdit()
{
    // The default: a card without fields has nothing to discard
}

QString PDFAppEditContentCard::getFocusStatusText(const QWidget* focused) const
{
    // The default: the focused part says nothing, the text of the tool and of the selection stays
    Q_UNUSED(focused);
    return QString();
}

void PDFAppEditContentCard::setEventStatusText(const QString& text)
{
    // The last call of the caller: the status bar is foreign code
    if (m_context)
    {
        m_context->setPartStatusText(QLatin1String(PDFAppEditContentCardStack::EVENT_STATUS_PART), text, false);
    }
}

PDFExpanderCard* PDFAppEditContentCard::addSection(const QString& title, const QString& sectionName)
{
    const QString key = sectionName.isEmpty() ? m_cardId : m_cardId + QLatin1Char('/') + sectionName;

    PDFExpanderCard* section = new PDFExpanderCard(title, this);
    section->setObjectName(QStringLiteral("editContentSection_") + key);
    section->setProperty("sectionKey", key);
    section->setExpanded(m_context && m_context->isSectionExpanded(key));
    connect(section, &PDFExpanderCard::expandedChanged, this, &PDFAppEditContentCard::onSectionExpandedChanged);

    m_layout->addWidget(section);
    m_sections.emplace_back(section);
    return section;
}

void PDFAppEditContentCard::retire()
{
    // The card ends (the stack shows it no more, or the tool closes): a value typed and not confirmed is forgotten
    // (R3-9: the discard signal of the context does not reach a retired card)
    discardPendingEdit();
}

void PDFAppEditContentCard::onSectionExpandedChanged(bool isExpanded)
{
    // The state lives in the context, so it survives the rebuild of the stack and the change of the language
    const PDFExpanderCard* section = qobject_cast<const PDFExpanderCard*>(sender());
    if (section && m_context)
    {
        m_context->setSectionExpanded(section->property("sectionKey").toString(), isExpanded);
    }
}

void PDFAppEditContentCard::onPendingEditsCommitRequested()
{
    commitPendingEdit();
}

void PDFAppEditContentCard::onPendingEditsDiscardRequested()
{
    discardPendingEdit();
}

// ---------------------------------------------------------------- the cards of this file

/// The card Selection (always the first one): the kind, the name, a subtitle, the path of the types and a note
/// (edit-content-v2 1647:21722, -nothing-selected, -multi-selected, -path-selected, -locked-click)
class PDFAppEditContentSelectionCard : public PDFAppEditContentCard
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentSelectionCard)

public:
    explicit PDFAppEditContentSelectionCard(PDFAppEditContentContext* context, QWidget* parent) :
        PDFAppEditContentCard(context, QLatin1String(PDFAppEditContentCardIds::SELECTION), parent)
    {
        m_section = addSection(tr("Selection"));
        QVBoxLayout* layout = nullptr;
        QWidget* content = PDFAppEditContentCardTools::createColumn(m_section, &layout);
        m_title = PDFAppEditContentCardTools::createLabel(QString(), PDFThemeFonts::Role::BodySemiBold, PDFThemeColors::TextPrimary, content);
        m_title->setObjectName(QStringLiteral("editContentSelectionTitle"));
        m_subtitle = PDFAppEditContentCardTools::createLabel(QString(), PDFThemeFonts::Role::CaptionRegular, PDFThemeColors::TextTertiary, content);
        m_subtitle->setObjectName(QStringLiteral("editContentSelectionSubtitle"));
        m_path = new PDFPathBar(content);
        m_path->setObjectName(QStringLiteral("editContentSelectionPath"));
        m_path->setBarSize(PDFPathBar::Size::Small);
        m_note = PDFAppEditContentCardTools::createNote(QString(), content);
        m_note->setObjectName(QStringLiteral("editContentSelectionNote"));
        layout->addWidget(m_title);
        layout->addWidget(m_subtitle);
        layout->addWidget(m_path);
        layout->addWidget(m_note);
        m_section->setContentWidget(content);

        connect(m_path, &PDFPathBar::segmentActivated, this, &PDFAppEditContentSelectionCard::onSegmentActivated);

        // R10 item 13: the state of typing (the caret, the selected characters) changes without a change of the selection:
        // the card reads it again from the event loop, once per turn
        if (PDFAppEditContentTextEditor* editor = PDFAppEditContentTextEditor::get(context))
        {
            PDFDeferredDeletion::connect(editor, &PDFAppEditContentTextEditor::stateChanged, this, &PDFAppEditContentSelectionCard::onEditorChanged);
        }

        // R11-16 (frame -text-find-replace): the current match of Find is the second line of a selected text
        if (PDFAppEditContentFindController* find = getFind(context))
        {
            PDFDeferredDeletion::connect(find, &PDFAppEditContentFindController::changed, this, &PDFAppEditContentSelectionCard::onEditorChanged);
        }

        // Stage E3: the state of the active tool (PDFAppEditContentTool::getSelectionInfo) changes without a change of the
        // selection - read again from the event loop, while the tool has or had something to say
        if (PDFAppEditContentToolController* controller = context ? context->getToolController() : nullptr)
        {
            PDFDeferredDeletion::connect(controller, &PDFAppEditContentToolController::stateChanged, this, &PDFAppEditContentSelectionCard::onToolStateChanged);
            PDFDeferredDeletion::connect(controller, &PDFAppEditContentToolController::activeToolChanged, this, &PDFAppEditContentSelectionCard::onEditorChanged);
        }

        // Stage E4: the pages of a use of a form come from the owners of the document, which the service of the patterns
        // collects in the background
        if (PDFAppEditContentPatternService* patterns = context ? qobject_cast<PDFAppEditContentPatternService*>(context->getService(QString::fromLatin1(PDFAppEditContentServiceIds::PATTERNS))) : nullptr)
        {
            PDFDeferredDeletion::connect(patterns, &PDFAppEditContentPatternService::choicesChanged, this, &PDFAppEditContentSelectionCard::onEditorChanged);
        }
    }

    static PDFAppEditContentFindController* getFind(const PDFAppEditContentContext* context)
    {
        return context ? qobject_cast<PDFAppEditContentFindController*>(context->getService(QString::fromLatin1(PDFAppEditContentServiceIds::FIND))) : nullptr;
    }

    /// "Match “Revenue” · line 1" while the current match of Find starts in the text (frame -text-find-replace); empty
    /// otherwise
    static QString getMatchSubtitle(const PDFAppEditContentContext* context, const PDFContentNodeReference& text)
    {
        const PDFAppEditContentFindController* find = getFind(context);
        if (!find || !find->isPanelVisible() || find->getMatchesContainer() != text.container)
        {
            return QString();
        }
        const int index = find->getCurrentIndex();
        if (index < 0 || size_t(index) >= find->getMatches().size())
        {
            return QString();
        }
        const PDFContentTextSearchMatch& match = find->getMatches()[size_t(index)];
        if (match.parts.empty() || match.parts.front().textObject != text.node)
        {
            return QString();
        }
        const PDFContentTextModel model = PDFContentTextCommands::getModel(context->getSession(), text);
        const size_t line = model.getLines().empty() ? 0 : model.getLineOfPosition(std::min(match.parts.front().firstItem, model.getItemCount()));
        return tr("Match “%1” · line %2").arg(match.text, PDFAppLocale::formatNumber(PDFInteger(line + 1)));
    }

    virtual void updateCard() override
    {
        PDFAppEditContentContext* context = getContext();
        m_isUpdateQueued = false;
        m_targets.clear();
        if (!context)
        {
            return;
        }

        // Stage E3: the state of the active tool first (a new shape, the node editing, a clipping path being drawn, ...)
        const PDFAppEditContentTool* tool = context->getToolController() ? context->getToolController()->getActiveTool() : nullptr;
        const PDFAppEditContentToolSelectionInfo info = tool ? tool->getSelectionInfo() : PDFAppEditContentToolSelectionInfo();
        const bool wasToolInfoShown = std::exchange(m_isToolInfoShown, info.isValid());
        if (info.isValid())
        {
            showToolInfo(info);
            return;
        }
        if (wasToolInfoShown)
        {
            // The parts the state of the tool hid are shown again; the branches below hide what they do not use
            m_subtitle->setVisible(true);
            m_path->setVisible(true);
            m_note->setVisible(true);
        }

        bool isTruncated = false;
        const std::vector<PDFAppEditContentCardTools::SelectedNode> nodes = PDFAppEditContentCardTools::getSelectedNodes(context, &isTruncated);
        const int count = context->getSelection() ? context->getSelection()->getCount() : 0;
        const PDFAppEditContentTextEditor* editor = PDFAppEditContentTextEditor::get(context);

        if (nodes.empty() && editor && editor->isNewTextPending() && !editor->isTyping())
        {
            showNewText(context);
        }
        else if (nodes.empty())
        {
            showNothing(context);
        }
        else if (count == 1)
        {
            // Typing in the selected text: the card tells the typing state of the frames (-text-caret, -text-selection,
            // -text-no-unicode, -text-new-box)
            const bool isTyped = editor && editor->isTyping() && editor->getTextNode() == nodes.front().reference;
            showOne(context, nodes.front(), isTyped ? editor : nullptr);
        }
        else
        {
            showMany(context, nodes, count);
        }
    }

private:
    /// A segment of the path: the node it selects, or an empty reference for the page
    struct Target
    {
        PDFContentNodeReference node;
        int leaveLevels = 0;    ///< Levels of the isolation to leave (a segment of a level above the edited one)
        bool isTypingEnded = false; ///< The text typed in: its segment ends typing (the text object stays selected)
    };

    void onEditorChanged()
    {
        if (m_isUpdateQueued || PDFDeferredDeletion::isRetired(this))
        {
            return;
        }
        m_isUpdateQueued = true;
        QMetaObject::invokeMethod(this, &PDFAppEditContentSelectionCard::onQueuedUpdate, Qt::QueuedConnection);
    }

    void onQueuedUpdate()
    {
        if (m_isUpdateQueued && !PDFDeferredDeletion::isRetired(this))
        {
            updateCard();
        }
    }

    /// Stage E3: the state of the active tool changed - the card reads it again, while the tool has or had something to
    /// say (the description of the selection follows the selection by itself)
    void onToolStateChanged()
    {
        const PDFAppEditContentContext* context = getContext();
        const PDFAppEditContentTool* tool = context && context->getToolController() ? context->getToolController()->getActiveTool() : nullptr;
        if (m_isToolInfoShown || (tool && tool->getSelectionInfo().isValid()))
        {
            onEditorChanged();
        }
    }

    /// Stage E3: the texts of the state of the active tool (PDFAppEditContentToolSelectionInfo; the frames of row 4 and of
    /// the images): what is empty is hidden; the segments of the breadcrumb are texts (no node to select)
    void showToolInfo(const PDFAppEditContentToolSelectionInfo& info)
    {
        m_section->setBadgeText(info.badge);
        m_title->setText(info.title);
        m_subtitle->setText(info.subtitle);
        m_subtitle->setVisible(!info.subtitle.isEmpty());
        m_path->setSegments(info.path);
        m_path->setVisible(!info.path.isEmpty());
        m_note->setText(info.note);
        m_note->setVisible(!info.note.isEmpty());
    }

    /// A new text before its first character (frame -text-new-box: the tag New)
    void showNewText(const PDFAppEditContentContext* context)
    {
        m_section->setBadgeText(tr("New"));
        m_title->setText(tr("New text block"));
        m_subtitle->setVisible(false);
        m_path->setSegments({ tr("Page %1").arg(PDFAppLocale::formatNumber(context->getPageIndex() + 1)), tr("Text") });
        m_targets.push_back(Target());
        m_targets.push_back(Target());
        m_path->setVisible(true);
        m_note->setText(tr("A block drawn by dragging wraps its lines; a text started by a click grows on one line."));
        m_note->setVisible(true);
    }

    /// The title, the subtitle and the badge of typing (frames -text-caret, -text-selection, -text-no-unicode,
    /// -text-new-box); \returns the line of the caret (0-based)
    size_t setTypingTexts(const PDFAppEditContentTextEditor* editor, const QString& kind)
    {
        const PDFContentTextModel& model = editor->getModel();
        const std::vector<PDFContentTextModelItem>& items = model.getItems();
        const std::vector<PDFContentTextLine>& lines = model.getLines();
        const size_t caret = std::min(editor->getCaret(), items.size());
        const size_t line = lines.empty() ? 0 : model.getLineOfPosition(caret);
        const int lineCount = int(std::max<size_t>(lines.size(), 1));
        const bool isNew = editor->getLastNewText().isValid() && editor->getLastNewText() == editor->getTextNode();

        // R13-6: the characters before the caret and in all, as the frames count them (a gap, which reads as a space,
        // included) - one rule for the card, the status and the announcement
        const int before = PDFAppEditContentTextEditor::getCharacterCount(model, 0, caret);
        const int all = PDFAppEditContentTextEditor::getCharacterCount(model, 0, items.size());

        const auto [first, count] = editor->getSelection();
        m_section->setBadgeText(isNew ? tr("New") : kind);
        if (const std::optional<size_t> glyph = editor->getSelectedGlyphWithoutUnicode())
        {
            // The one selected glyph without a Unicode value: its advance along the base line in points
            const PDFContentTextModelItem& item = items[*glyph];
            const QTransform toContainer = item.textMatrix * model.getMatrix();
            const qreal advance = QLineF(toContainer.map(QPointF(0.0, 0.0)), toContainer.map(QPointF(item.advance, 0.0))).length();
            const QString fontName = PDFAppEditContentTextEditTool::getGlyphFontName(model, *glyph);
            m_section->setBadgeText(tr("Glyph"));
            m_title->setText(fontName.isEmpty() ? tr("Glyph %1").arg(item.cid) : tr("Glyph %1 of %2").arg(item.cid).arg(fontName));
            m_subtitle->setText(tr("No Unicode value · advance %1 pt").arg(PDFAppEditContentCardTools::formatReal(advance, 1)));
        }
        else if (count > 0)
        {
            // The selected characters and their text (a long one shortened)
            const int selected = PDFAppEditContentTextEditor::getCharacterCount(model, first, count);
            constexpr int MAXIMUM_QUOTED = 40;
            QString text = editor->getSelectedText().simplified();
            if (text.size() > MAXIMUM_QUOTED)
            {
                text = text.left(MAXIMUM_QUOTED - 1) + QStringLiteral("…");
            }
            m_title->setText(tr("%Ln character(s) selected", nullptr, selected));
            m_subtitle->setText(tr("“%1” · line %2 of %3").arg(text).arg(PDFAppLocale::formatNumber(PDFInteger(line + 1))).arg(PDFAppLocale::formatNumber(PDFInteger(lineCount))));
        }
        else if (isNew)
        {
            // R13-7, frame -text-new-box while typing in the new block: its lines and characters
            m_title->setText(tr("New text block"));
            m_subtitle->setText(tr("%Ln line(s)", nullptr, lineCount) + QStringLiteral(" · ") + tr("%Ln character(s)", nullptr, all));
        }
        else
        {
            // The caret: the line, the character, the font and the size of the character in front of it
            const PDFContentTextRangeState state = model.getRangeState(caret > 0 ? caret - 1 : 0, 1);
            QString subtitle = tr("Line %1 of %2 · character %3 of %4").arg(PDFAppLocale::formatNumber(PDFInteger(line + 1)), PDFAppLocale::formatNumber(PDFInteger(lineCount)),
                                                                           PDFAppLocale::formatNumber(PDFInteger(before)), PDFAppLocale::formatNumber(PDFInteger(all)));
            if (state.fontName && !state.fontName->isEmpty() && state.fontSize)
            {
                subtitle = tr("%1 · %2 %3 pt").arg(subtitle, *state.fontName, PDFAppEditContentCardTools::formatReal(*state.fontSize, 1));
            }
            m_title->setText(tr("%1 · typing").arg(kind));
            m_subtitle->setText(subtitle);
        }
        m_subtitle->setVisible(true);
        return line;
    }

    void showNothing(const PDFAppEditContentContext* context)
    {
        m_section->setBadgeText(QString());
        m_title->setText(tr("Nothing selected"));
        m_subtitle->setVisible(false);
        m_path->setVisible(false);
        m_note->setVisible(true);

        const bool isLockedClick = context->isCardRequested(QLatin1String(PDFAppEditContentCardIds::LOCKED_OBJECT)) && context->getLockedClickNode().isValid();
        if (isLockedClick)
        {
            m_note->setText(tr("The clicked object is locked: it cannot be selected, moved or changed on the page, and a click goes through it to the object below. "
                               "The gray frame with its name stays until the next click."));
        }
        else
        {
            m_note->setText(tr("Click an object on the page or in the Objects tab. Double-click a text to type in it, a path to edit its nodes, a group to enter it. "
                               "Tools in the toolbar add new content."));
        }
    }

    /// The values of the one selected node, which cost a walk over its subtree (the box of a group, the glyphs of a
    /// text): computed once per version of the container and node (R7-9), not at every rebuild of the stack
    struct Measure
    {
        std::weak_ptr<const PDFContentContainer> container;
        PDFContentNodeId node;
        QRectF box;             ///< In the space the user sees (R5-6)
        int lines = 0;
        int characters = 0;
    };

    const Measure& getMeasure(const PDFAppEditContentContext* context, const PDFAppEditContentCardTools::SelectedNode& selected)
    {
        const PDFContentContainerPointer container = context->getContainer();
        if (m_measure.container.lock() == container && m_measure.node == selected.node->getId())
        {
            return m_measure;
        }

        m_measure = Measure();
        m_measure.container = container;
        m_measure.node = selected.node->getId();
        const QRectF box = PDFAppEditContentGeometryHelper::getPageBoundingBox(context, selected.reference);
        m_measure.box = box.isNull() ? QRectF() : PDFAppEditContentCardTools::getDisplayedPageMatrix(context).mapRect(box);
        if (selected.node->getKind() == PDFContentNodeKind::TextObject)
        {
            // The lines by the rule of the core (the tree's one source of truth, R7-10), the characters = the glyphs of the
            // shows (PDFContentDisplay::getText takes every glyph item); one visit per node of the text object
            m_measure.lines = PDFAppEditContentObjectsModel::getLineCount(*selected.node);
            std::vector<const PDFContentNode*> stack = { selected.node.get() };
            while (!stack.empty())
            {
                const PDFContentNode* current = stack.back();
                stack.pop_back();
                for (const PDFContentTextItem& item : current->getData().textItems)
                {
                    m_measure.characters += item.kind == PDFContentTextItem::Kind::Glyph ? 1 : 0;
                }
                for (const PDFContentNodePointer& child : current->getChildren())
                {
                    stack.push_back(child.get());
                }
            }
        }
        return m_measure;
    }

    /// R21-11, the frame -tiling-pattern ("Fill: tiling pattern P1"): the kind of the pattern of the fill of a path in
    /// the sentence and the name of the pattern in the resources of the container of the path (no name: the kind
    /// alone); \p label is the kind of the service, the answer for a pattern, which cannot be described
    static QString getFillPatternText(const PDFAppEditContentContext* context, const PDFContentNodeReference& node, const QString& label)
    {
        const PDFContentEditSession* session = context->getSession();
        const PDFContentContainerPointer container = session ? session->getContainer(node.container) : nullptr;
        const PDFObject pattern = container ? PDFContentPatterns::getPatternOfNode(session, node.container, node.node, false) : PDFObject();
        const std::optional<PDFContentPatternInfo> info = pattern.isNull() ? std::nullopt : PDFContentPatterns::describe(session, pattern);
        if (!info)
        {
            return tr("Fill: %1").arg(label);
        }

        const QString name = QString::fromLatin1(container->getResources().getName(PDFContentResourceCategory::Pattern, pattern));
        QString text;
        if (info->kind != PDFContentPatternInfo::Kind::Shading)
        {
            text = tr("Fill: tiling pattern %1");
        }
        else
        {
            // ISO 32000-2, 8.7.4.5: 1 function-based, 2 axial, 3 radial, 4 - 7 meshes
            switch (info->shadingType)
            {
                case 1:
                    text = tr("Fill: function shading %1");
                    break;
                case 2:
                    text = tr("Fill: axial shading %1");
                    break;
                case 3:
                    text = tr("Fill: radial shading %1");
                    break;
                default:
                    text = tr("Fill: mesh shading %1");
                    break;
            }
        }
        return text.arg(name).trimmed();
    }

    /// Whether the subpaths of a path are closed (the frame -path-selected: "open subpaths"); a path, which is painted
    /// by s, b or b*, closes its subpaths. One pass over the segments.
    static QString getSubpathText(const PDFContentNode::Data& data)
    {
        size_t subpaths = 0;
        bool isOpen = false;
        bool isCurrentClosed = true;
        for (const PDFContentPath::Segment& segment : data.path.getSegments())
        {
            if (segment.type == PDFContentPath::SegmentType::MoveTo)
            {
                isOpen = isOpen || (subpaths > 0 && !isCurrentClosed);
                ++subpaths;
                isCurrentClosed = false;
            }
            else if (segment.type == PDFContentPath::SegmentType::Close)
            {
                isCurrentClosed = true;
            }
        }
        isOpen = !data.paint.closeBeforePaint && (isOpen || (subpaths > 0 && !isCurrentClosed));
        if (subpaths > 1)
        {
            return isOpen ? tr("open subpaths") : tr("closed subpaths");
        }
        return isOpen ? tr("open") : tr("closed");
    }

    /// The pixels of an image object and the resolution it is placed at (the frame -image-selected: "1,280 × 598 px ·
    /// placed at 562 ppi"; the resolution as the card Image computes it - the larger of the two axes); empty for an
    /// inline image or an object without its sizes
    static QString getImageText(const PDFAppEditContentContext* context, const PDFContentNodeReference& image)
    {
        const PDFContentEditSession* session = context->getSession();
        const PDFContentContainerPointer container = session->getContainer(image.container);
        const PDFContentNodePointer node = container ? container->getNode(image.node) : PDFContentNodePointer();
        if (!node || node->getData().isInlineImage)
        {
            return QString();
        }

        const PDFContentNode::Data& data = node->getData();
        const PDFObject object = data.xobject.isValid() ? session->getObjectByReference(data.xobject)
                                                        : session->getObject(container->getResources().getObject(PDFContentResourceCategory::XObject, data.resourceName));
        if (!object.isStream())
        {
            return QString();
        }
        const PDFDictionary* dictionary = object.getStream()->getDictionary();
        const PDFObject width = session->getObject(dictionary->get("Width"));
        const PDFObject height = session->getObject(dictionary->get("Height"));
        if (!width.isInt() || !height.isInt() || width.getInteger() <= 0 || height.getInteger() <= 0)
        {
            return QString();
        }

        QString text = tr("%1 × %2 px").arg(PDFAppLocale::formatNumber(width.getInteger()), PDFAppLocale::formatNumber(height.getInteger()));
        if (const std::optional<QTransform> matrix = PDFAppEditContentImageService::getImageToPageMatrix(context, image))
        {
            const QPointF origin = matrix->map(QPointF(0.0, 0.0));
            const qreal pageWidth = QLineF(origin, matrix->map(QPointF(1.0, 0.0))).length();
            const qreal pageHeight = QLineF(origin, matrix->map(QPointF(0.0, 1.0))).length();
            if (pageWidth > 0.0 && pageHeight > 0.0)
            {
                const double resolution = qMax(double(width.getInteger()) * 72.0 / pageWidth, double(height.getInteger()) * 72.0 / pageHeight);
                if (std::isfinite(resolution) && resolution < 1.0e9)
                {
                    text = tr("%1 · placed at %2 ppi").arg(text, PDFAppLocale::formatNumber(qint64(std::llround(resolution))));
                }
            }
        }
        return text;
    }

    void showOne(const PDFAppEditContentContext* context, const PDFAppEditContentCardTools::SelectedNode& selected, const PDFAppEditContentTextEditor* typing)
    {
        const PDFContentContainerPointer container = context->getContainer();
        const PDFDocument* document = context->getSession()->getDocument();
        const PDFContentNode& node = *selected.node;
        const QString kind = PDFAppEditContentCardTools::getKindTitle(node, document);
        m_section->setBadgeText(kind);

        QString title = kind;
        QStringList subtitle;
        const Measure& measure = getMeasure(context, selected);
        const QRectF box = measure.box;
        const double factor = PDFAppEditContentCardTools::getUnitFactor(context);
        const QString size = box.isNull() ? QString() : tr("%1 × %2 %3").arg(PDFAppEditContentCardTools::formatReal(box.width() / factor, 1),
                                                                             PDFAppEditContentCardTools::formatReal(box.height() / factor, 1),
                                                                             PDFAppEditContentCardTools::getUnitSuffix(context));

        switch (node.getKind())
        {
            case PDFContentNodeKind::Path:
            {
                const PDFContentNode::Data& nodeData = node.getData();
                if (nodeData.path.isRectangle())
                {
                    title = tr("%1 · rectangle").arg(kind);
                    if (!size.isEmpty())
                    {
                        subtitle << size;
                    }
                }
                else
                {
                    // The drawn segments, as the row of the tree counts them (R7-10); the subtitle of the frame
                    // -path-selected: whether its subpaths are open, then what it paints ("open subpaths · stroke only")
                    title = tr("%1 · %Ln segment(s)", nullptr, PDFAppEditContentObjectsModel::getSegmentCount(node)).arg(kind);
                    subtitle << getSubpathText(nodeData);
                }
                // Stage E4 (the frame -tiling-pattern): a fill by a pattern names the pattern instead of the paint
                const PDFAppEditContentPatternService* patterns = qobject_cast<const PDFAppEditContentPatternService*>(context->getService(QString::fromLatin1(PDFAppEditContentServiceIds::PATTERNS)));
                const QString fillPattern = patterns && nodeData.paint.fill ? patterns->getPaintLabel(selected.reference, false) : QString();
                if (!fillPattern.isEmpty())
                {
                    subtitle = QStringList{ getFillPatternText(context, selected.reference, fillPattern) };
                }
                else if (nodeData.paint.fill && nodeData.paint.stroke)
                {
                    subtitle << tr("fill and stroke");
                }
                else if (nodeData.paint.fill)
                {
                    subtitle << tr("fill only");
                }
                else if (nodeData.paint.stroke)
                {
                    subtitle << tr("stroke only");
                }
                break;
            }

            case PDFContentNodeKind::TextObject:
            {
                if (measure.characters > 0)
                {
                    title = tr("%1 · %Ln line(s)", nullptr, measure.lines).arg(kind);
                    const QString match = getMatchSubtitle(context, selected.reference);
                    subtitle << (match.isEmpty() ? tr("%Ln character(s)", nullptr, measure.characters) : match);
                }
                break;
            }

            case PDFContentNodeKind::Group:
            case PDFContentNodeKind::MarkedContent:
            {
                // The objects as the tree has rows for them; a marked content adds its description (the name of the
                // layer, an artifact, the tag) as its row does. A clipping group (the frame -clip-made: "Clipping group ·
                // 1 object" / "Clipped by Ellipse · 273 × 114 pt") counts the clipped objects, not its clipping path,
                // and names the shape of the path.
                const int rows = PDFAppEditContentObjectsModel::getChildRowCount(node);
                const PDFContentNodeId clipId = node.getKind() == PDFContentNodeKind::Group ? PDFContentShapeCommands::getClippingPath(*container, node.getId()) : PDFContentNodeId();
                const PDFContentNodePointer clip = clipId.isValid() ? container->getNode(clipId) : PDFContentNodePointer();
                title = tr("%1 · %Ln object(s)", nullptr, clip ? qMax(0, rows - 1) : rows).arg(kind);
                if (node.getKind() == PDFContentNodeKind::MarkedContent)
                {
                    subtitle << PDFAppEditContentObjectsModel::getDescription(node, document);
                }
                if (clip)
                {
                    const QString shape = PDFAppEditContentTools::getPathShapeName(PDFAppEditContentTools::getPathShape(clip->getData().path));
                    subtitle << (shape.isEmpty() ? tr("Clipped by a path") : tr("Clipped by %1").arg(shape));
                }
                if (!size.isEmpty())
                {
                    subtitle << size;
                }
                break;
            }

            case PDFContentNodeKind::Image:
            {
                // The frame -image-selected: "1,280 × 598 px · placed at 562 ppi"
                subtitle << getImageText(context, selected.reference);
                break;
            }

            case PDFContentNodeKind::Opaque:
                subtitle << node.getData().opaqueReason;
                break;

            case PDFContentNodeKind::Shading:
            {
                // Stage E4 (the frame -shading): "Shading · axial" / "Footer band · 2 color stops" - the name of the
                // object as its row has it (FX28, L4), then the stops of an editable axial or radial shading; another one
                // keeps the size
                const PDFAppEditContentShadingTarget target = PDFAppEditContentShadingTarget::read(context, selected.reference);
                subtitle << PDFAppEditContentObjectsModel::getDescription(node, document);
                if (target.isEditable())
                {
                    title = target.model.isRadial() ? tr("%1 · radial").arg(kind) : tr("%1 · axial").arg(kind);
                    // (a shading has two stops at least: the plural form only)
                    subtitle << tr("%Ln color stops", nullptr, int(target.model.stops.size()));
                }
                else if (!size.isEmpty())
                {
                    subtitle << size;
                }
                break;
            }

            case PDFContentNodeKind::FormUse:
            {
                // Stage E4 (the frames -form-xobject, -transparency-group): "Form XObject · <name>" / "3 objects inside ·
                // used on pages 3 and 41"; a transparency group by the number of its objects
                const PDFContentContainerPointer formContainer = node.getData().xobject.isValid() ? context->getSession()->getContainer(PDFContentContainerKey::createForm(node.getData().xobject))
                                                                                                    : PDFContentContainerPointer();
                if (PDFContentTransparencyGroups::isGroup(context->getSession(), selected.reference.container, node.getId()))
                {
                    if (formContainer && formContainer->getRoot())
                    {
                        title = tr("%1 · %Ln object(s)", nullptr, PDFAppEditContentObjectsModel::getChildRowCount(*formContainer->getRoot())).arg(kind);
                    }
                }
                else
                {
                    const QString name = PDFAppEditContentObjectsModel::getDescription(node, document);
                    title = name.isEmpty() ? kind : tr("%1 · %2").arg(kind, name);
                }
                subtitle << getFormUseSubtitle(context, selected.reference, node);
                break;
            }

            default:
                if (!size.isEmpty())
                {
                    subtitle << size;
                }
                break;
        }

        m_title->setText(title);
        subtitle.removeAll(QString());
        m_subtitle->setText(subtitle.join(QStringLiteral(" · ")));
        m_subtitle->setVisible(!subtitle.isEmpty());
        const size_t typingLine = typing ? setTypingTexts(typing, kind) : 0;

        // The path of the types: the page, the levels of the isolation, the groups above the node, the node
        QStringList segments;
        segments << tr("Page %1").arg(PDFAppLocale::formatNumber(context->getPageIndex() + 1));
        m_targets.push_back(Target());
        const std::vector<PDFAppEditContentIsolationLevel>& levels = context->getIsolationPath();
        for (size_t i = 0; i < levels.size(); ++i)
        {
            // Stage E4 (the frame -isolation, coordinator's item 32): the card names the levels by their kinds, the bar of
            // the isolation by the names of the objects
            segments << getLevelKind(context, levels[i]);
            Target target;
            target.leaveLevels = int(levels.size() - i - 1);
            m_targets.push_back(target);
        }
        if (!m_targets.empty())
        {
            m_targets.front().leaveLevels = int(levels.size());
        }

        // The ancestors from the root (not the root itself; bounded by the depth of the tree)
        std::vector<PDFContentNodePointer> ancestors;
        PDFContentNodeId parentId = node.getParentId();
        const PDFContentNodeId editedRoot = context->getEditedRoot().node;
        for (int depth = 0; parentId.isValid() && depth <= PDFContentContainer::MAXIMUM_DEPTH + 2; ++depth)
        {
            PDFContentNodePointer parent = container->getNode(parentId);
            if (!parent || parent->getKind() == PDFContentNodeKind::Root || parentId == editedRoot)
            {
                break;
            }
            ancestors.push_back(parent);
            parentId = parent->getParentId();
        }
        for (auto it = ancestors.crbegin(); it != ancestors.crend(); ++it)
        {
            segments << PDFAppEditContentCardTools::getKindTitle(**it, document);
            Target target;
            target.node = PDFContentNodeReference{ container->getKey(), (*it)->getId() };
            m_targets.push_back(target);
        }
        segments << kind;
        Target target;
        target.node = selected.reference;
        target.isTypingEnded = typing != nullptr;
        m_targets.push_back(target);
        // R13-7: the caret in a new block (frame -text-new-box): the path ends with the text, the note of the new block
        const bool isNewBlock = typing && !typing->hasSelection() && typing->getLastNewText().isValid() && typing->getLastNewText() == typing->getTextNode();
        if (typing && !isNewBlock)
        {
            // Typing: the line of the caret is the last segment (frames -text-caret, -text-selection), a glyph after it
            // (-text-no-unicode); the text is a link, which ends typing
            segments << tr("Line %1").arg(PDFAppLocale::formatNumber(PDFInteger(typingLine + 1)));
            m_targets.push_back(Target());
            if (typing->getSelectedGlyphWithoutUnicode())
            {
                segments << tr("Glyph");
                m_targets.push_back(Target());
            }
        }
        m_path->setSegments(segments);
        m_path->setVisible(true);

        // The contextual transition of the node (zadani_gui.md 4.16): only when a tool edits it (not while it is edited)
        // An image has no note (the frame -image-selected; its editor crops, the status bar says so)
        const PDFAppEditContentRegistry* registry = context->getRegistry();
        const bool hasEditor = !typing && registry && node.getKind() != PDFContentNodeKind::Image && registry->findEditorTool(node, *container);
        m_note->setVisible(hasEditor || isNewBlock);
        if (isNewBlock)
        {
            m_note->setText(tr("A block drawn by dragging wraps its lines; a text started by a click grows on one line."));
        }
        else if (hasEditor)
        {
            m_note->setText(node.getKind() == PDFContentNodeKind::Path ? tr("Double-click the path, or press Enter, to edit its nodes.")
                                                                       : tr("Double-click the object, or press Enter, to edit it."));
        }
    }

    /// The kind of a level of the isolation (stage E4): of the use, through which a form was entered ("Form XObject",
    /// "Transparency group"), "Tiling pattern" for a pattern cell, of the root node for a group; the title of the level,
    /// when its node is gone
    static QString getLevelKind(const PDFAppEditContentContext* context, const PDFAppEditContentIsolationLevel& level)
    {
        if (level.entry.isValid() && level.root.container.kind == PDFContentContainerKey::Kind::PatternCell)
        {
            return tr("Tiling pattern");
        }

        const PDFContentNodeReference reference = level.entry.isValid() ? level.entry : level.root;
        const PDFContentEditSession* session = context->getSession();
        const PDFContentContainerPointer container = session ? session->getContainer(reference.container) : PDFContentContainerPointer();
        const PDFContentNodePointer node = container ? container->getNode(reference.node) : PDFContentNodePointer();
        return node ? PDFAppEditContentCardTools::getKindTitle(*node, session->getDocument()) : level.title;
    }

    /// The facts of a use of a form (the frames -form-xobject, -transparency-group): the objects inside of the form, the
    /// pages, which show it ("used on pages 3 and 41"); a transparency group says how it is written
    static QStringList getFormUseSubtitle(const PDFAppEditContentContext* context, const PDFContentNodeReference& use, const PDFContentNode& node)
    {
        QStringList subtitle;
        const PDFContentEditSession* session = context->getSession();
        const PDFObjectReference form = node.getData().xobject;
        const PDFContentContainerPointer formContainer = form.isValid() ? session->getContainer(PDFContentContainerKey::createForm(form)) : PDFContentContainerPointer();
        const bool isGroup = PDFContentTransparencyGroups::isGroup(session, use.container, use.node);
        if (formContainer && formContainer->getRoot() && !isGroup)
        {
            const int count = PDFAppEditContentObjectsModel::getChildRowCount(*formContainer->getRoot());
            // FX28 (L4): an empty form says so, never "0 objects inside"
            subtitle << (count == 0 ? tr("nothing inside") : (count == 1 ? tr("1 object inside") : tr("%Ln objects inside", nullptr, count)));
        }

        if (isGroup)
        {
            subtitle << tr("Written as a form XObject with a group dictionary");
            return subtitle;
        }

        // The pages by contract 8 (indices from 0; a number, which is not exact, is "at least")
        const PDFContentSharedUses uses = form.isValid() ? PDFAppEditContentGroupCards::getUses(context, form) : PDFContentSharedUses();
        QStringList pages;
        for (const PDFInteger page : uses.pages)
        {
            pages << PDFAppLocale::formatNumber(page + 1);
        }
        if (pages.size() == 1)
        {
            subtitle << tr("used on page %1").arg(pages.front());
        }
        else if (pages.size() > 1)
        {
            const QString last = pages.takeLast();
            subtitle << tr("used on pages %1 and %2").arg(pages.join(QStringLiteral(", ")), last);
        }
        return subtitle;
    }

    void showMany(const PDFAppEditContentContext* context, const std::vector<PDFAppEditContentCardTools::SelectedNode>& nodes, int count)
    {
        m_section->setBadgeText(QString());
        m_title->setText(tr("%Ln object(s)", nullptr, count));

        // The kinds of the first objects (a list of 100 000 kinds would say nothing)
        constexpr size_t MAXIMUM_LISTED = 6;
        QStringList kinds;
        for (size_t i = 0; i < nodes.size() && i < MAXIMUM_LISTED; ++i)
        {
            // A path with the name of its shape (the frame -path-operations: "Path Rectangle, Path Ellipse")
            const PDFContentNode& node = *nodes[i].node;
            const QString kind = PDFAppEditContentCardTools::getKindTitle(node, context->getSession()->getDocument());
            const QString shape = node.getKind() == PDFContentNodeKind::Path ? PDFAppEditContentTools::getPathShapeName(PDFAppEditContentTools::getPathShape(node.getData().path)) : QString();
            kinds << (shape.isEmpty() ? kind : tr("%1 %2").arg(kind, shape));
        }
        QString list = kinds.join(QStringLiteral(", "));
        if (size_t(count) > MAXIMUM_LISTED)
        {
            list += QStringLiteral(", …");
        }
        m_subtitle->setText(list);
        m_subtitle->setVisible(true);
        m_path->setVisible(false);
        m_note->setText(tr("A value that differs between the objects shows as Mixed; typing a value sets it for all of them."));
        m_note->setVisible(true);
    }

    void onSegmentActivated(int index)
    {
        // A link of the path selects that level (the last segment is the node itself, no link)
        PDFAppEditContentContext* context = getContext();
        if (!context || index < 0 || size_t(index) >= m_targets.size())
        {
            return;
        }

        const Target target = m_targets[size_t(index)];
        if (target.isTypingEnded)
        {
            // The text typed in: typing ends (Select is the tool again), the text stays selected
            context->getToolController()->activateSelectTool();
        }
        else if (target.node.isValid())
        {
            context->getSelection()->setNode(target.node);
        }
        else if (target.leaveLevels > 0)
        {
            context->requestLeaveIsolation(target.leaveLevels);
        }
        else
        {
            context->getSelection()->clear();
        }
    }

    PDFExpanderCard* m_section = nullptr;
    PDFLabel* m_title = nullptr;
    PDFLabel* m_subtitle = nullptr;
    PDFPathBar* m_path = nullptr;
    PDFLabel* m_note = nullptr;
    std::vector<Target> m_targets;
    Measure m_measure;
    bool m_isUpdateQueued = false;      ///< onQueuedUpdate is posted (one per turn of the event loop)
    bool m_isToolInfoShown = false;     ///< Stage E3: the card shows the state of the active tool (showToolInfo)
};

/// The card Locked object (-locked-click): the clicked object is locked; Unlock
class PDFAppEditContentLockedObjectCard : public PDFAppEditContentCard
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentLockedObjectCard)

public:
    explicit PDFAppEditContentLockedObjectCard(PDFAppEditContentContext* context, QWidget* parent) :
        PDFAppEditContentCard(context, QLatin1String(PDFAppEditContentCardIds::LOCKED_OBJECT), parent)
    {
        PDFExpanderCard* section = addSection(tr("Locked object"));
        QVBoxLayout* layout = nullptr;
        QWidget* content = PDFAppEditContentCardTools::createColumn(section, &layout);
        m_text = PDFAppEditContentCardTools::createLabel(QString(), PDFThemeFonts::Role::Small, PDFThemeColors::TextSecondary, content);
        m_text->setObjectName(QStringLiteral("editContentLockedText"));
        m_unlock = new QPushButton(tr("Unlock"), content);
        m_unlock->setObjectName(QStringLiteral("editContentUnlock"));
        QHBoxLayout* actions = new QHBoxLayout();
        actions->setContentsMargins(0, 0, 0, 0);
        actions->addWidget(m_unlock);
        actions->addStretch(1);
        layout->addWidget(m_text);
        layout->addLayout(actions);
        section->setContentWidget(content);

        connect(m_unlock, &QPushButton::clicked, this, &PDFAppEditContentLockedObjectCard::onUnlockClicked);
    }

    virtual void updateCard() override
    {
        const PDFAppEditContentContext* context = getContext();
        if (!context)
        {
            return;
        }

        const PDFContentNodeReference& reference = context->getLockedClickNode();
        const PDFContentContainerPointer container = context->getSession()->getContainer(reference.container);
        const PDFContentNodePointer node = container ? container->getNode(reference.node) : PDFContentNodePointer();
        const QString kind = node ? PDFAppEditContentCardTools::getKindTitle(*node, context->getSession()->getDocument()) : tr("The object");

        // The key of the action Lock, as the registry has it (the frame shows the key of a draft)
        QString key;
        if (const PDFAppEditContentActionEntry* lock = context->getRegistry()->findAction(QLatin1String(PDFAppEditContentActionIds::LOCK)))
        {
            const std::vector<PDFAppEditContentActionEntry::Key> keys = lock->getKeys();
            if (!keys.empty())
            {
                key = keys.front().sequence.toString(QKeySequence::NativeText);
            }
        }

        if (key.isEmpty())
        {
            m_text->setText(tr("%1 is locked. Unlock it here, or by the lock in its row of the Objects tab.").arg(kind));
        }
        else
        {
            m_text->setText(tr("%1 is locked. Unlock it here, by the lock in its row of the Objects tab, or select the row and press %2.").arg(kind, key));
        }
        m_unlock->setEnabled(node && context->getSession()->isNodeLocked(reference));
    }

private:
    void onUnlockClicked()
    {
        // The lock is a state of the session, no command (QE.8); the card goes with the next rebuild of the stack
        PDFAppEditContentContext* context = getContext();
        if (!context)
        {
            return;
        }

        const PDFContentNodeReference reference = context->getLockedClickNode();
        QPointer<PDFAppEditContentContext> guard(context);
        context->getSession()->setNodeLocked(reference, false);
        if (guard && !PDFDeferredDeletion::isRetired(guard))
        {
            guard->setLockedClickNode(PDFContentNodeReference());
        }
        if (guard && !PDFDeferredDeletion::isRetired(guard))
        {
            guard->setCardRequested(QLatin1String(PDFAppEditContentCardIds::LOCKED_OBJECT), false);
        }
    }

    PDFLabel* m_text = nullptr;
    QPushButton* m_unlock = nullptr;
};

/// The card Annotations and fields (-annotations-underlay, -annotations-hidden): the dimmed underlay
class PDFAppEditContentAnnotationsCard : public PDFAppEditContentCard
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentAnnotationsCard)

public:
    explicit PDFAppEditContentAnnotationsCard(PDFAppEditContentContext* context, QWidget* parent) :
        PDFAppEditContentCard(context, QLatin1String(PDFAppEditContentCardIds::ANNOTATIONS), parent)
    {
        PDFExpanderCard* section = addSection(tr("Annotations and fields"));
        QVBoxLayout* layout = nullptr;
        QWidget* content = PDFAppEditContentCardTools::createColumn(section, &layout);
        m_underlay = new QCheckBox(tr("Show as a dimmed underlay"), content);
        m_underlay->setObjectName(QStringLiteral("editContentAnnotationsUnderlay"));
        layout->addWidget(m_underlay);
        layout->addWidget(PDFAppEditContentCardTools::createNote(tr("Comments, links and form fields are not page content. They are drawn dimmed so that you can see where "
                                                                    "they are; they cannot be selected here, and a link does not move with the text under it."), content));
        section->setContentWidget(content);

        connect(m_underlay, &QCheckBox::clicked, this, &PDFAppEditContentAnnotationsCard::onUnderlayClicked);
    }

    virtual void updateCard() override
    {
        if (const PDFAppEditContentContext* context = getContext())
        {
            m_underlay->setChecked(context->getOptions()->getBool(QLatin1String(PDFAppEditContentOptions::SHOW_ANNOTATIONS)));
        }
    }

private:
    void onUnderlayClicked(bool isChecked)
    {
        // A display option: no command, no undo step (zadani_gui.md 4.26)
        if (PDFAppEditContentContext* context = getContext())
        {
            context->getOptions()->setValue(QLatin1String(PDFAppEditContentOptions::SHOW_ANNOTATIONS), isChecked);
        }
    }

    QCheckBox* m_underlay = nullptr;
};

/// The card Preview (-preview): the options of the exact rendering
class PDFAppEditContentPreviewCard : public PDFAppEditContentCard
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentPreviewCard)

public:
    explicit PDFAppEditContentPreviewCard(PDFAppEditContentContext* context, QWidget* parent) :
        PDFAppEditContentCard(context, QLatin1String(PDFAppEditContentCardIds::PREVIEW), parent)
    {
        PDFExpanderCard* section = addSection(tr("Preview"));
        QVBoxLayout* layout = nullptr;
        QWidget* content = PDFAppEditContentCardTools::createColumn(section, &layout);
        m_overprint = new QCheckBox(tr("Simulate overprint"), content);
        m_overprint->setObjectName(QStringLiteral("editContentPreviewOverprint"));
        m_annotations = new QCheckBox(tr("Show annotations and fields"), content);
        m_annotations->setObjectName(QStringLiteral("editContentPreviewAnnotations"));
        m_paper = new PDFComboBox(content);
        m_paper->setObjectName(QStringLiteral("editContentPreviewPaper"));
        m_paper->setCompact(true);
        m_paper->addItem(tr("White"), QStringLiteral("#ffffff"));
        m_paper->addItem(tr("Light gray"), QStringLiteral("#ebebeb"));
        m_paper->addItem(tr("Cream"), QStringLiteral("#f8f3e6"));
        layout->addWidget(m_overprint);
        layout->addWidget(m_annotations);
        layout->addWidget(PDFAppEditContentCardTools::createFieldRow(tr("Paper color"), m_paper, content, 150));
        layout->addWidget(PDFAppEditContentCardTools::createNote(tr("The editing view draws every object with simple painting so that it stays easy to select and move. "
                                                                    "Preview shows the true result before you apply the changes."), content));
        section->setContentWidget(content);

        connect(m_overprint, &QCheckBox::clicked, this, &PDFAppEditContentPreviewCard::onOverprintClicked);
        connect(m_annotations, &QCheckBox::clicked, this, &PDFAppEditContentPreviewCard::onAnnotationsClicked);
        connect(m_paper, &PDFComboBox::activated, this, &PDFAppEditContentPreviewCard::onPaperActivated);
    }

    virtual void updateCard() override
    {
        const PDFAppEditContentContext* context = getContext();
        if (!context)
        {
            return;
        }

        const PDFAppEditContentOptions* options = context->getOptions();
        m_overprint->setChecked(options->getBool(QLatin1String(PDFAppEditContentOptions::PREVIEW_OVERPRINT)));
        m_annotations->setChecked(options->getBool(QLatin1String(PDFAppEditContentOptions::PREVIEW_ANNOTATIONS)));

        // A color of the stored parameter, which is none of the items, is shown as its own item
        const QString paper = options->getValue(QLatin1String(PDFAppEditContentOptions::PREVIEW_PAPER_COLOR)).toString().toLower();
        int index = m_paper->findData(paper);
        if (index < 0 && QColor::isValidColorName(paper))
        {
            m_paper->addItem(paper, paper);
            index = m_paper->count() - 1;
        }
        m_paper->setCurrentIndex(index);
    }

private:
    void onOverprintClicked(bool isChecked)
    {
        if (PDFAppEditContentContext* context = getContext())
        {
            context->getOptions()->setValue(QLatin1String(PDFAppEditContentOptions::PREVIEW_OVERPRINT), isChecked);
        }
    }

    void onAnnotationsClicked(bool isChecked)
    {
        if (PDFAppEditContentContext* context = getContext())
        {
            context->getOptions()->setValue(QLatin1String(PDFAppEditContentOptions::PREVIEW_ANNOTATIONS), isChecked);
        }
    }

    void onPaperActivated(int index)
    {
        PDFAppEditContentContext* context = getContext();
        if (context && index >= 0)
        {
            context->getOptions()->setValue(QLatin1String(PDFAppEditContentOptions::PREVIEW_PAPER_COLOR), m_paper->itemData(index).toString());
        }
    }

    QCheckBox* m_overprint = nullptr;
    QCheckBox* m_annotations = nullptr;
    PDFComboBox* m_paper = nullptr;
};

// ---------------------------------------------------------------- the entries of this file

/// The entry of the card Selection: always the first card, also with nothing selected (not in Preview)
class PDFAppEditContentSelectionCardEntry : public PDFAppEditContentCardEntry
{
public:
    virtual QString getId() const override { return QLatin1String(PDFAppEditContentCardIds::SELECTION); }
    virtual bool isShown(const PDFAppEditContentContext* context) const override { return context && !context->isPreviewActive(); }
    virtual PDFAppEditContentCard* createCard(PDFAppEditContentContext* context, QWidget* parent) const override { return new PDFAppEditContentSelectionCard(context, parent); }

    /// Its path selects and leaves levels: usable on a read-only page and during a run (R7-8)
    virtual bool isChangingModel() const override { return false; }
};

/// The entry of the card Locked object: requested by a click on a locked object (P11 sets the node)
class PDFAppEditContentLockedObjectCardEntry : public PDFAppEditContentCardEntry
{
public:
    virtual QString getId() const override { return QLatin1String(PDFAppEditContentCardIds::LOCKED_OBJECT); }

    virtual bool isShown(const PDFAppEditContentContext* context) const override
    {
        return PDFAppEditContentCardTools::isSelectionStateShown(context) && context->isCardRequested(getId()) && context->getLockedClickNode().isValid();
    }

    virtual PDFAppEditContentCard* createCard(PDFAppEditContentContext* context, QWidget* parent) const override { return new PDFAppEditContentLockedObjectCard(context, parent); }

    /// Unlock changes a state of the session, no command (QE.8): usable on a read-only page and during a run (R7-8)
    virtual bool isChangingModel() const override { return false; }
};

/// The entry of the card Annotations and fields: nothing selected on a page with annotations
class PDFAppEditContentAnnotationsCardEntry : public PDFAppEditContentCardEntry
{
public:
    virtual QString getId() const override { return QLatin1String(PDFAppEditContentCardIds::ANNOTATIONS); }

    virtual bool isShown(const PDFAppEditContentContext* context) const override
    {
        if (!PDFAppEditContentCardTools::isSelectionStateShown(context) || !context->getSelection()->isEmpty())
        {
            return false;
        }

        const PDFDocument* document = context->getSession()->getDocument();
        const PDFInteger pageIndex = context->getPageIndex();
        return document && pageIndex >= 0 && pageIndex < PDFInteger(document->getCatalog()->getPageCount()) &&
               !document->getCatalog()->getPage(size_t(pageIndex))->getAnnotations().empty();
    }

    virtual PDFAppEditContentCard* createCard(PDFAppEditContentContext* context, QWidget* parent) const override { return new PDFAppEditContentAnnotationsCard(context, parent); }

    /// A display option (zadani_gui.md 4.26)
    virtual bool isChangingModel() const override { return false; }
};

/// The entry of the card Preview: Preview is on (it is the only card then)
class PDFAppEditContentPreviewCardEntry : public PDFAppEditContentCardEntry
{
public:
    virtual QString getId() const override { return QLatin1String(PDFAppEditContentCardIds::PREVIEW); }
    virtual bool isShown(const PDFAppEditContentContext* context) const override { return context && context->isPreviewActive(); }
    virtual PDFAppEditContentCard* createCard(PDFAppEditContentContext* context, QWidget* parent) const override { return new PDFAppEditContentPreviewCard(context, parent); }

    /// The options of Preview are display options (zadani_gui.md 4.15)
    virtual bool isChangingModel() const override { return false; }
};

// ---------------------------------------------------------------- PDFAppEditContentCardStack

PDFAppEditContentCardStack::PDFAppEditContentCardStack(PDFAppEditContentContext* context, QWidget* parent) :
    BaseClass(parent),
    PDFRetirable(this),
    m_context(context)
{
    setObjectName(QStringLiteral("editContentCards"));
    m_layout = new QVBoxLayout(this);
    m_layout->setContentsMargins(0, 0, 0, 0);
    m_layout->setSpacing(PDFAppEditContentCard::SECTION_GAP);
    m_layout->addStretch(1);

    if (!context)
    {
        return;
    }

    // Every change only schedules the rebuild (from the event loop). The context and its children live longer than
    // the stack (a part): the connections are cut by the retire of the stack.
    PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::cardsChanged, this, &PDFAppEditContentCardStack::onStateChanged);
    PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::previewActiveChanged, this, &PDFAppEditContentCardStack::onStateChanged);
    PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::editingAllowedChanged, this, &PDFAppEditContentCardStack::onStateChanged);
    PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::pageChanged, this, &PDFAppEditContentCardStack::onStateChanged);
    PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::containerChanged, this, &PDFAppEditContentCardStack::onStateChanged);
    PDFDeferredDeletion::connect(context->getSelection(), &PDFAppEditContentSelection::changed, this, &PDFAppEditContentCardStack::onContentChanged);
    PDFDeferredDeletion::connect(context->getOptions(), &PDFAppEditContentOptions::changed, this, &PDFAppEditContentCardStack::onStateChanged);
    PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::sessionReplaced, this, &PDFAppEditContentCardStack::onSessionReplaced);

    // Stage E3: the active tool may restrict the cards (PDFAppEditContentToolEntry::getCardIds: a mode shows the
    // cards of its frame), so a change of the tool or of its target rebuilds the stack
    PDFDeferredDeletion::connect(context->getToolController(), &PDFAppEditContentToolController::activeToolChanged, this, &PDFAppEditContentCardStack::onStateChanged);
    connectSession();

    // FX28: the status text of the focused part of a card follows the focus (a signal, no timer)
    if (QApplication* application = qobject_cast<QApplication*>(QCoreApplication::instance()))
    {
        PDFDeferredDeletion::connect(application, &QApplication::focusChanged, this, &PDFAppEditContentCardStack::onFocusChanged);
    }

    // The first cards now: the stack is created by the shell, not inside of a signal of a card
    onRebuild();
}

void PDFAppEditContentCardStack::connectSession()
{
    // The old session of a reload is disconnected and deleted by the context (its connections die with it)
    PDFContentEditSession* session = m_context ? m_context->getSession() : nullptr;
    if (session)
    {
        PDFDeferredDeletion::connect(session, &PDFContentEditSession::modelChanged, this, &PDFAppEditContentCardStack::onContentChanged);
        PDFDeferredDeletion::connect(session, &PDFContentEditSession::editorStateChanged, this, &PDFAppEditContentCardStack::onStateChanged);
    }
}

void PDFAppEditContentCardStack::onSessionReplaced()
{
    // A new session of a new version of the document (PDFAppEditContentContext::reloadDocument): the cards read it at
    // the rebuild (pageChanged follows; the caches of the cards are keyed by the container objects of the old session)
    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }
    connectSession();
    scheduleRebuild();
}

PDFAppEditContentCardStack::~PDFAppEditContentCardStack()
{
    // ~QWidget deletes the children after this destructor; a focused card calls QWidget::clearFocus then, and its
    // focusChanged must not reach the slot of a stack, whose derived part is gone (as PDFAppScrollArea)
    if (QApplication* application = qobject_cast<QApplication*>(QCoreApplication::instance()))
    {
        disconnect(application, &QApplication::focusChanged, this, &PDFAppEditContentCardStack::onFocusChanged);
    }
}

QStringList PDFAppEditContentCardStack::getCardIds() const
{
    QStringList ids;
    for (const QPointer<PDFAppEditContentCard>& card : m_cards)
    {
        if (card)
        {
            ids << card->getCardId();
        }
    }
    return ids;
}

PDFAppEditContentCard* PDFAppEditContentCardStack::getCard(const QString& cardId) const
{
    for (const QPointer<PDFAppEditContentCard>& card : m_cards)
    {
        if (card && card->getCardId() == cardId)
        {
            return card.data();
        }
    }
    return nullptr;
}

void PDFAppEditContentCardStack::registerParts(PDFAppEditContentRegistry* registry)
{
    registry->addCard(std::make_unique<PDFAppEditContentSelectionCardEntry>());
    registry->addCard(std::make_unique<PDFAppEditContentLockedObjectCardEntry>());
    registry->addCard(std::make_unique<PDFAppEditContentAnnotationsCardEntry>());
    registry->addCard(std::make_unique<PDFAppEditContentPreviewCardEntry>());
}

void PDFAppEditContentCardStack::retire()
{
    // The scheduled rebuild is dropped (step 8 of the retire removes the posted call as well); the status texts of the
    // cards go with the stack
    m_isRebuildScheduled = false;
    m_focusStatusText.clear();
    const QPointer<PDFAppEditContentContext> context = m_context;
    if (context)
    {
        context->setPartStatusText(QLatin1String(EVENT_STATUS_PART), QString(), false);
    }
    if (context)
    {
        context->setPartStatusText(QLatin1String(FOCUS_STATUS_PART), QString(), false);
    }
}

void PDFAppEditContentCardStack::scheduleRebuild()
{
    if (m_isRebuildScheduled || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    m_isRebuildScheduled = true;
    QMetaObject::invokeMethod(this, &PDFAppEditContentCardStack::onRebuild, Qt::QueuedConnection);
}

void PDFAppEditContentCardStack::onStateChanged()
{
    scheduleRebuild();
}

void PDFAppEditContentCardStack::onContentChanged()
{
    // The rule of the event texts (FX28): a converted color is told until the selection or the model changes - the
    // command of the event emits its change before the card sets the text
    scheduleRebuild();
    if (m_context && !PDFDeferredDeletion::isRetired(this))
    {
        m_context->setPartStatusText(QLatin1String(EVENT_STATUS_PART), QString(), false);
    }
}

void PDFAppEditContentCardStack::onFocusChanged(QWidget* old, QWidget* now)
{
    Q_UNUSED(old);
    Q_UNUSED(now);
    updateFocusStatus(true);
}

void PDFAppEditContentCardStack::updateFocusStatus(bool isFocusChange)
{
    if (!m_context || PDFDeferredDeletion::isRetired(this) || PDFDeferredDeletion::isRetired(m_context))
    {
        return;
    }

    // A popup (the list of a combo box) holds the focus while it is open: the text of the part, which opened it, stays
    if (QApplication::activePopupWidget())
    {
        return;
    }

    QWidget* focused = QApplication::focusWidget();
    QString text;
    for (const QPointer<PDFAppEditContentCard>& card : m_cards)
    {
        if (card && focused && (card == focused || card->isAncestorOf(focused)))
        {
            text = card->getFocusStatusText(focused);
            break;
        }
    }

    // The focus moved to another part (or out of the cards, to the canvas or a tab): the text of an event goes
    const bool isEventEnded = isFocusChange && text != m_focusStatusText;
    m_focusStatusText = text;
    const QPointer<PDFAppEditContentContext> context = m_context;
    if (isEventEnded)
    {
        // The status bar is foreign code: only the context is used after the signal (a QPointer)
        context->setPartStatusText(QLatin1String(EVENT_STATUS_PART), QString(), false);
    }

    // The last call
    if (context)
    {
        context->setPartStatusText(QLatin1String(FOCUS_STATUS_PART), text, false);
    }
}

void PDFAppEditContentCardStack::onRebuild()
{
    m_isRebuildScheduled = false;
    if (!m_context || PDFDeferredDeletion::isRetired(this) || PDFDeferredDeletion::isRetired(m_context))
    {
        return;
    }

    // The cards of the entries shown, in the fixed order of the registry; a card shown before is kept. Whether a card
    // changes the model is asked of its entry (R7-8), not of a list of identifiers here.
    // Stage E3: the cards of the active tool (PDFAppEditContentToolEntry::getCardIds; empty = no restriction). The
    // list only hides: a card of it is still shown by its own entry. A card requested by the context (Keyboard,
    // Locked object, Grid and units) is not restricted. Preview needs no rule here: it ends every mode (the
    // controller returns to Select before this rebuild runs from the event loop).
    const PDFAppEditContentToolController* controller = m_context->getToolController();
    const PDFAppEditContentToolEntry* toolEntry = controller ? controller->getActiveToolEntry() : nullptr;
    const QStringList toolCards = toolEntry ? toolEntry->getCardIds(m_context) : QStringList();

    // Stage E5 (the skeleton): a card, which stands instead of the cards of the selection (PDFAppEditContentCardEntry::
    // isExclusive - the cards of a tag, of the artifacts, of the reading order). While one is shown, only such cards,
    // the requested cards and the card Preview are shown.
    bool isExclusiveShown = false;
    for (const PDFAppEditContentCardEntry* entry : m_context->getRegistry()->getCards())
    {
        if (entry->isShown(m_context) && entry->isExclusive(m_context))
        {
            isExclusiveShown = true;
            break;
        }
    }

    std::vector<QPointer<PDFAppEditContentCard>> cards;
    std::set<const PDFAppEditContentCard*> displayCards;
    for (const PDFAppEditContentCardEntry* entry : m_context->getRegistry()->getCards())
    {
        if (!entry->isShown(m_context))
        {
            continue;
        }

        if (isExclusiveShown && !entry->isExclusive(m_context) && !m_context->isCardRequested(entry->getId()) &&
            entry->getId() != QLatin1StringView(PDFAppEditContentCardIds::PREVIEW))
        {
            continue;
        }

        if (!toolCards.isEmpty() && !toolCards.contains(entry->getId()) && !m_context->isCardRequested(entry->getId()))
        {
            continue;
        }

        PDFAppEditContentCard* card = getCard(entry->getId());
        if (!card)
        {
            card = entry->createCard(m_context, this);
            if (!card)
            {
                continue;
            }
        }
        cards.emplace_back(card);
        if (!entry->isChangingModel())
        {
            displayCards.insert(card);
        }
    }

    // The cards, which are not shown any more, go (the rebuild runs from the event loop, never inside of a signal of
    // a card)
    for (const QPointer<PDFAppEditContentCard>& card : m_cards)
    {
        if (card && std::find(cards.cbegin(), cards.cend(), card) == cards.cend())
        {
            m_layout->removeWidget(card);
            PDFDeferredDeletion::retireLater(card);
        }
    }
    m_cards = cards;

    // The order of the layout: the cards from the top, then the stretch
    for (int i = 0; i < int(m_cards.size()); ++i)
    {
        m_layout->removeWidget(m_cards[size_t(i)]);
        m_layout->insertWidget(i, m_cards[size_t(i)]);
    }

    // Every card reads the state again; a card may not survive a foreign slot of an update (a QPointer is checked)
    const std::vector<QPointer<PDFAppEditContentCard>> shown = m_cards;
    for (const QPointer<PDFAppEditContentCard>& card : shown)
    {
        if (card && !PDFDeferredDeletion::isRetired(card))
        {
            card->updateCard();
            if (!card || !m_context)
            {
                continue;
            }

            // A card, which changes the model, is disabled while the editing is paused (Preview, a run, a read-only
            // page); a card of the display, of the selection or of the state of the session stays usable
            card->setEnabled(displayCards.count(card.data()) > 0 || m_context->isEditingAllowed());
            card->show();
        }
    }

    // Contract 9, item 6: the icon buttons of the cards built now and of the rows a card built in its update (a retired
    // card or row is skipped by the walk)
    PDFAppEditContentAccessibility::applyButtonNames(this);

    // FX28: the focused part of a card may say something else now (the last call: it may emit)
    updateFocusStatus(false);
}

}   // namespace pdf

#include "moc_pdfappeditcontentcards.cpp"
