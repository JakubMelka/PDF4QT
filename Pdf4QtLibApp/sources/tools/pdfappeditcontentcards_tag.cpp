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

// Edit Content, stage E5: the cards of the tags. The contract (9) is the head comment of pdfappeditcontentcards_tag.h;
// the texts and measures of the frames -structure, -structure-tag-selection, -structure-artifact and of the card Layer
// and tag: pe5_figma_texts.md, sections 1, 2, 5, 6.

#include "pdfappeditcontentcards_tag.h"

#include "pdfappeditcontentcards.h"
#include "pdfappeditcontentcontext.h"
#include "pdfappeditcontentpanels_objects.h"
#include "pdfappeditcontentpanels_structure.h"
#include "pdfappeditcontentregistry.h"
#include "pdfappeditcontentscene.h"
#include "pdfappeditcontentselection.h"
#include "pdfappeditcontentview.h"
#include "pdfapplocale.h"
#include "pdfcomponentsections.h"
#include "pdffluentwidgets.h"
#include "pdfthemecolors.h"
#include "pdfthemefonts.h"
#include "pdfthemeiconengine.h"
#include "pdfthememanager.h"

#include "pdfcontentcommands_structure.h"
#include "pdfcontenteditsession.h"
#include "pdfcontentstructuretypes.h"
#include "pdfcontenttagging.h"
#include "pdfcontenttextlayout.h"
#include "pdffont.h"
#include "pdfpainterutils.h"

#include <QAction>
#include <QCheckBox>
#include <QCoreApplication>
#include <QCursor>
#include <QEvent>
#include <QGraphicsItem>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QMenu>
#include <QPainter>
#include <QPen>
#include <QPointF>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTransform>
#include <QVBoxLayout>

#include <algorithm>
#include <limits>
#include <map>
#include <optional>
#include <memory>
#include <set>
#include <unordered_map>
#include <utility>
#include <vector>

namespace pdf
{

/// The small rules and texts of the cards of the tags
class PDFAppEditContentTagCardsHelper
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentTagCardsHelper)

public:
    PDFAppEditContentTagCardsHelper() = delete;

    /// The widths of the combo boxes of the frames (Type, Language, Tag, Type and Subtype of an artifact: 170)
    static constexpr int COMBO_WIDTH = 170;

    /// The structure model of the session; nullptr while it is not read
    static PDFContentStructureModelPointer getModel(const PDFAppEditContentContext* context)
    {
        const PDFContentEditSession* session = context ? context->getSession() : nullptr;
        return session ? session->getStructure() : nullptr;
    }

    /// Asks for the structure model: the service of the tab Structure is the one caller of requestStructure; without
    /// it this file asks itself
    static void ensureModel(PDFAppEditContentContext* context)
    {
        PDFContentEditSession* session = context ? context->getSession() : nullptr;
        if (!session || session->getStructure())
        {
            return;
        }
        if (PDFAppEditContentStructureService* service = qobject_cast<PDFAppEditContentStructureService*>(context->getService(QString::fromLatin1(PDFAppEditContentServiceIds::STRUCTURE))))
        {
            service->ensureModel();
        }
        else
        {
            session->requestStructure();
        }
    }

    /// The edited container is a loaded page (the core tags the content of a page only; a level of the isolation of a
    /// group of the page edits the container of the page, a level of a form or of a pattern cell another container)
    static bool isPageEdited(const PDFAppEditContentContext* context)
    {
        return context && context->getContainerKey().kind == PDFContentContainerKey::Kind::Page && context->getContainer();
    }

    /// The selected elements, which the model has (not removed, not the root)
    static std::vector<PDFContentStructureElementId> getElements(const PDFAppEditContentContext* context, const PDFContentStructureModel* model)
    {
        std::vector<PDFContentStructureElementId> elements;
        if (!context || !model || !context->getStructureSelection().isElements())
        {
            return elements;
        }
        for (const PDFContentStructureElementId id : context->getStructureSelection().elements)
        {
            const PDFContentStructureElement* element = id > 0 ? model->getElement(id) : nullptr;
            if (element && !element->isRemoved)
            {
                elements.push_back(id);
            }
        }
        return elements;
    }

    /// A count for a text of %Ln
    static int getCount(size_t count)
    {
        return int(std::min<size_t>(count, size_t(std::numeric_limits<int>::max())));
    }

    /// "1 object", "2 objects"
    static QString getObjectsText(PDFInteger count)
    {
        const int value = getCount(size_t(std::max<PDFInteger>(count, 0)));
        return value == 1 ? tr("%Ln object", nullptr, value) : tr("%Ln objects", nullptr, value);
    }

    /// The widget is \p focused or holds it
    static bool isFocusIn(const QWidget* focused, const QWidget* widget)
    {
        return focused && widget && (focused == widget || widget->isAncestorOf(focused));
    }

    /// The header \p header is the one of the row \p rowHeader (by the element; a missing header by its identifier)
    static bool isSameHeader(const PDFContentTableHeader& rowHeader, const PDFContentTableHeader& header)
    {
        return rowHeader.element >= 0 ? header.element == rowHeader.element : header.identifier == rowHeader.identifier;
    }

    /// The headers have the header of the row
    static bool hasHeader(const std::vector<PDFContentTableHeader>& headers, const PDFContentTableHeader& rowHeader)
    {
        for (const PDFContentTableHeader& header : headers)
        {
            if (isSameHeader(rowHeader, header))
            {
                return true;
            }
        }
        return false;
    }

    /// The type of an element as the cards show it ("P", "Heading1 (H1)")
    static QString getTypeText(const PDFContentStructureElement& element)
    {
        return PDFContentStructureTypes::getElementText(element.type, element.standardType);
    }

    /// A "Key value row" (28 px, the key Regular 12 text/tertiary 120 px, the value Medium 12 text/primary at the right)
    static QWidget* createKeyValueRow(const QString& key, PDFLabel* value, QWidget* parent)
    {
        QWidget* row = new QWidget(parent);
        row->setMinimumHeight(28);
        QHBoxLayout* layout = new QHBoxLayout(row);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(12);
        PDFLabel* keyLabel = PDFAppEditContentCardTools::createLabel(key, PDFThemeFonts::Role::Small, PDFThemeColors::TextTertiary, row);
        keyLabel->setFixedWidth(120);
        value->setParent(row);
        value->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        value->setWordWrap(false);
        layout->addWidget(keyLabel);
        layout->addWidget(value, 1);
        return row;
    }

    /// A field with its label above (Medium 12 text/secondary, gap 4) and an optional note below (frame -structure)
    static QWidget* createLabeledField(const QString& label, QWidget* field, const QString& note, QWidget* parent)
    {
        QWidget* column = new QWidget(parent);
        QVBoxLayout* layout = new QVBoxLayout(column);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(4);
        PDFLabel* text = PDFAppEditContentCardTools::createLabel(label, PDFThemeFonts::Role::SmallMedium, PDFThemeColors::TextSecondary, column);
        text->setBuddy(field);
        field->setParent(column);
        if (field->accessibleName().isEmpty())
        {
            field->setAccessibleName(label);
        }
        layout->addWidget(text);
        layout->addWidget(field);
        if (!note.isEmpty())
        {
            layout->addWidget(PDFAppEditContentCardTools::createLabel(note, PDFThemeFonts::Role::CaptionRegular, PDFThemeColors::TextMuted, column));
        }
        return column;
    }

    /// The characters of the text of a header cell in the choice Headers (one line of the card; then "…")
    static constexpr int MAXIMUM_HEADER_TEXT = 48;

    /// The objects of a page tried for the text of a header cell (the first text wins)
    static constexpr size_t MAXIMUM_HEADER_OBJECTS = 8;

    /// One line of at most MAXIMUM_HEADER_TEXT characters, cut with "…" (never between the two halves of a surrogate pair)
    static QString getShortText(const QString& text)
    {
        QString result = text.simplified();
        if (result.size() > MAXIMUM_HEADER_TEXT)
        {
            qsizetype length = MAXIMUM_HEADER_TEXT;
            if (result.at(length - 1).isHighSurrogate())
            {
                --length;
            }
            result = result.left(length).trimmed() + QChar(0x2026);
        }
        return result;
    }

    /// The text position moves from the text item \p previous (shown in the vertical writing mode: \p isVertical) to the
    /// text matrix \p next otherwise than by the advance of that item: a new line - a Td, T*, Tm, ' or " between two
    /// shows (ISO 32000-2, 9.4.2, 9.4.3). After an item Tm = [1 0 0 1 tx ty] x Tm (9.4.4): the horizontal writing mode
    /// moves by tx = the advance of the item, ty = 0; the vertical one by tx = 0 and a ty, which the item does not keep
    /// (PDFContentTextItem::advance is 0 there), so a move along the y axis of the text space is the same line there.
    /// The move is read in the text space of the previous matrix, so it holds for a rotated or skewed Tm too; a change
    /// of the matrix itself (Tm) is a new line.
    static bool isNewLine(const PDFContentTextItem& previous, bool isVertical, const QTransform& next)
    {
        // A move by a fraction of a text space unit is no new line (the numbers of the layout are not exact)
        constexpr qreal TOLERANCE = 0.01;
        constexpr qreal MATRIX_TOLERANCE = 1e-6;

        const QTransform& matrix = previous.textMatrix;
        const qreal linear[] = { matrix.m11() - next.m11(), matrix.m12() - next.m12(), matrix.m21() - next.m21(), matrix.m22() - next.m22() };
        for (const qreal difference : linear)
        {
            if (qAbs(difference) > MATRIX_TOLERANCE)
            {
                return true;
            }
        }

        bool isInvertible = false;
        const QTransform inverse = matrix.inverted(&isInvertible);
        if (!isInvertible)
        {
            return true;
        }

        const QPointF move = inverse.map(QPointF(next.dx(), next.dy()));
        if (isVertical)
        {
            return qAbs(move.x()) > TOLERANCE;
        }
        return qAbs(move.x() - previous.advance) > TOLERANCE || qAbs(move.y()) > TOLERANCE;
    }

    /// The text of the glyphs of the marked contents of an item (its own sequences - not the whole text object around
    /// them, which may hold the sequences of other cells): a space between two sequences, at a new line (isNewLine)
    /// and at a large move of TJ. The walk ends, when \p maximum characters are there; it visits each node of the
    /// sequences at most once, PDFContentContainer::MAXIMUM_DEPTH levels.
    static QString getSequenceText(const PDFContentContainer& container, const PDFContentTaggedItem& item, qsizetype maximum)
    {
        QString text;
        for (const PDFContentNodeId& id : item.sequences)
        {
            const PDFContentNodePointer sequence = container.getNode(id);
            if (!sequence || text.size() > maximum)
            {
                continue;
            }

            // The previous text item of the sequence and the writing mode of its show
            const PDFContentTextItem* previous = nullptr;
            bool isPreviousVertical = false;
            if (!text.isEmpty() && !text.endsWith(QLatin1Char(' ')))
            {
                text += QLatin1Char(' ');
            }
            std::vector<std::pair<const PDFContentNode*, int>> stack;
            stack.emplace_back(sequence.get(), 0);
            while (!stack.empty() && text.size() <= maximum)
            {
                const auto [node, depth] = stack.back();
                stack.pop_back();
                if (node->getKind() == PDFContentNodeKind::TextShow)
                {
                    const PDFContentTextState& state = node->getData().textState;
                    const bool isVertical = state.font && state.font->getCMap() && state.font->getCMap()->isVertical();
                    for (const PDFContentTextItem& textItem : node->getData().textItems)
                    {
                        if (text.size() > maximum)
                        {
                            break;
                        }
                        const bool isGap = (textItem.kind == PDFContentTextItem::Kind::Spacer && textItem.adjustment < -250.0) ||
                                           (previous && isNewLine(*previous, isPreviousVertical, textItem.textMatrix));
                        if (isGap && !text.isEmpty() && !text.endsWith(QLatin1Char(' ')))
                        {
                            text += QLatin1Char(' ');
                        }
                        if (textItem.kind == PDFContentTextItem::Kind::Glyph)
                        {
                            text += textItem.unicode;
                        }
                        previous = &textItem;
                        isPreviousVertical = isVertical;
                    }
                    continue;
                }
                if (depth >= PDFContentContainer::MAXIMUM_DEPTH)
                {
                    continue;
                }
                const std::vector<PDFContentNodePointer>& children = node->getChildren();
                for (auto it = children.crbegin(); it != children.crend(); ++it)
                {
                    stack.emplace_back(it->get(), depth + 1);
                }
            }
        }
        return text.simplified();
    }

    /// The number of the texts of header cells made (PDFAppEditContentTagCards::getHeaderTextCount)
    static inline quint64 s_headerTextCount = 0;

    /// The number of the passes over the items of the content of a page, which look for the items of header cells
    /// (PDFAppEditContentTagCards::getHeaderItemPassCount)
    static inline quint64 s_headerItemPassCount = 0;

    /// The items of the header cells \p cells among the items of the content of a page (ONE pass over them) and the
    /// number of the header items each object of the page is in
    static std::unordered_map<PDFContentStructureElementId, const PDFContentTaggedItem*> getHeaderItems(const PDFContentTaggedPage& content,
                                                                                                        const std::vector<PDFContentStructureElementId>& cells,
                                                                                                        std::map<PDFContentNodeId, int>* objectUses)
    {
        ++s_headerItemPassCount;
        std::unordered_map<PDFContentStructureElementId, const PDFContentTaggedItem*> items;
        const std::set<PDFContentStructureElementId> headerCells(cells.cbegin(), cells.cend());
        for (const PDFContentTaggedItem& item : content.items)
        {
            if (headerCells.count(item.element) && items.emplace(item.element, &item).second)
            {
                for (const PDFContentNodeId& object : item.objects)
                {
                    ++(*objectUses)[object];
                }
            }
        }
        return items;
    }

    /// The text of a header cell in the choice Headers (zadani.md 12.8: "the row shows the text of the cell"): the text
    /// of the glyphs of its own sequences on the shown page; when they have none, the text of a text object of its
    /// content, which no other header cell has (as the tab Objects quotes it, without the quotes - a text object, which
    /// holds the sequences of several cells, is the text of none of them); else its /ActualText, /Alt, /T, else its type
    /// with its number among the header cells ("TH 3"); one line, shortened. \p item: its item of the shown page
    /// (nullptr: no content there or not known); \p objectUses: the header items each object of the page is in.
    static QString getHeaderText(const PDFContentStructureElement& element, size_t index, const PDFContentTaggedItem* item,
                                 const std::map<PDFContentNodeId, int>& objectUses, const PDFContentContainer* container, const PDFDocument* document)
    {
        ++s_headerTextCount;
        if (item && container)
        {
            const QString text = getSequenceText(*container, *item, MAXIMUM_HEADER_TEXT + 1);
            if (!text.isEmpty())
            {
                return getShortText(text);
            }
        }
        for (size_t i = 0; item && container && i < item->objects.size() && i < MAXIMUM_HEADER_OBJECTS; ++i)
        {
            auto itUse = objectUses.find(item->objects[i]);
            if (itUse != objectUses.cend() && itUse->second > 1)
            {
                continue;
            }
            const PDFContentNodePointer node = container->getNode(item->objects[i]);
            const QString description = node ? PDFAppEditContentObjectsModel::getDescription(*node, document) : QString();
            if (description.size() > 2 && description.front() == QChar(0x201C) && description.back() == QChar(0x201D))
            {
                return getShortText(description.mid(1, description.size() - 2));
            }
        }
        for (const std::optional<QString>* text : { &element.actualText, &element.alternateText, &element.title })
        {
            if (*text && !(*text)->trimmed().isEmpty())
            {
                return getShortText(**text);
            }
        }
        return tr("%1 %2").arg(getTypeText(element), PDFAppLocale::formatNumber(PDFInteger(index + 1)));
    }

    /// The objects of the items of a classified page, whose element is one of \p elements or below one of them, in
    /// the order of the items, each once - no walk of the container: a climb by the parents from the element of each
    /// item (bounded by the depth), the answer of every element on the way remembered (one set for all the climbs)
    static std::vector<PDFContentNodeId> getItemObjects(const PDFContentTaggedPage& content, const PDFContentStructureModel& model,
                                                        const std::vector<PDFContentStructureElementId>& elements)
    {
        const std::set<PDFContentStructureElementId> selected(elements.cbegin(), elements.cend());
        std::map<PDFContentStructureElementId, bool> isBelow;
        std::set<PDFContentNodeId> seen;
        std::vector<PDFContentNodeId> result;
        for (const PDFContentTaggedItem& item : content.items)
        {
            std::vector<PDFContentStructureElementId> chain;
            bool isSelected = false;
            PDFContentStructureElementId current = item.element;
            for (int depth = 0; current > 0 && depth <= PDFContentStructureModel::MAXIMUM_DEPTH; ++depth)
            {
                if (selected.count(current))
                {
                    isSelected = true;
                    break;
                }
                auto it = isBelow.find(current);
                if (it != isBelow.cend())
                {
                    isSelected = it->second;
                    break;
                }
                chain.push_back(current);
                const PDFContentStructureElement* element = model.getElement(current);
                if (!element || element->isRemoved)
                {
                    break;
                }
                current = element->parent;
            }
            for (const PDFContentStructureElementId element : chain)
            {
                isBelow[element] = isSelected;
            }
            if (isSelected)
            {
                for (const PDFContentNodeId& object : item.objects)
                {
                    if (seen.insert(object).second)
                    {
                        result.push_back(object);
                    }
                }
            }
        }
        return result;
    }

    /// The name of an object for the texts: the quoted text of a text object, else its kind ("Path")
    static QString getNodeName(const PDFAppEditContentContext* context, const PDFContentNodeReference& reference)
    {
        const PDFContentEditSession* session = context ? context->getSession() : nullptr;
        const PDFContentContainerPointer container = session ? session->getContainer(reference.container) : nullptr;
        const PDFContentNodePointer node = container ? container->getNode(reference.node) : nullptr;
        if (!node)
        {
            return QString();
        }
        const PDFDocument* document = session->getDocument();
        const QString description = PDFAppEditContentObjectsModel::getDescription(*node, document);
        return description.startsWith(QChar(0x201C)) ? description : PDFAppEditContentObjectsModel::getKindText(*node, document);
    }

    /// The row of an object in the card Content of the tag: its kind and its description
    static QString getObjectRowText(const PDFContentNode& node, const PDFDocument* document)
    {
        const QString kind = PDFAppEditContentObjectsModel::getKindText(node, document);
        const QString description = PDFAppEditContentObjectsModel::getDescription(node, document);
        return description.isEmpty() ? kind : tr("%1 · %2").arg(kind, description);
    }

    /// The objects of the artifacts of the shown page, which may be changed (the targets of the card Artifact)
    static std::vector<PDFContentNodeReference> getArtifactNodes(const PDFAppEditContentContext* context)
    {
        std::vector<PDFContentNodeReference> nodes;
        const PDFContentTaggedPagePointer content = context ? PDFAppEditContentStructureService::getPageContentOf(context) : nullptr;
        if (!content || content->container != context->getContainerKey())
        {
            return nodes;
        }
        for (const PDFContentNodeId& id : content->getArtifactObjects())
        {
            const PDFContentNodeReference reference{ content->container, id };
            if (context->isNodeChangeable(reference))
            {
                nodes.push_back(reference);
            }
        }
        return nodes;
    }

    /// A name in the middle of a sentence: its first letter in lower case, unless the name begins with an abbreviation
    /// ("PDF")
    static QString getLowerName(const QString& name)
    {
        if (name.size() >= 2 && name[0].isUpper() && name[1].isUpper())
        {
            return name;
        }
        return name.isEmpty() ? name : name.front().toLower() + name.mid(1);
    }

    /// The names of the artifacts as one sentence-case list: "Header, page number, path ×2" (frame
    /// -structure-artifact); "…" at the end, when some names were left out
    static QString getNameList(const std::vector<std::pair<QString, PDFInteger>>& names, bool isCut)
    {
        QStringList parts;
        for (const auto& [name, count] : names)
        {
            const QString text = parts.isEmpty() ? name : getLowerName(name);
            parts << (count > 1 ? tr("%1 ×%2").arg(text, PDFAppLocale::formatNumber(count)) : text);
        }
        if (isCut)
        {
            parts << QStringLiteral("…");
        }
        return parts.join(tr(", "));
    }

    /// The status text by the focus of a field of the cards ("Alternate text of the tag “Figure” · ...")
    static QString getFieldStatusText(const QString& field, const QString& type, const QString& purpose)
    {
        return type.isEmpty() ? tr("%1 · %2").arg(field, purpose) : tr("%1 of the tag “%2” · %3").arg(field, type, purpose);
    }
};

// ---------------------------------------------------------------------------------------------------------------------
//  PDFAppEditContentTagCards: the shared answers
// ---------------------------------------------------------------------------------------------------------------------

std::vector<PDFAppEditContentActionChoice> PDFAppEditContentTagCards::getTagAsChoices(const PDFAppEditContentContext* context)
{
    using Helper = PDFAppEditContentTagCardsHelper;

    // The rows of the frame -structure-tag-selection in its order: the short list, a separator, Artifact, a separator,
    // More Types... (no icon). Artifact is not offered for the artifacts themselves.
    std::vector<PDFAppEditContentActionChoice> choices;
    for (const QByteArray& type : PDFContentStructureTypes::getMenuTypes())
    {
        PDFAppEditContentActionChoice choice;
        choice.id = QString::fromLatin1(CHOICE_TYPE_PREFIX) + QString::fromLatin1(type);
        choice.title = PDFContentStructureTypes::getMenuText(type);
        choice.iconName = QStringLiteral("structure-tag");
        choices.push_back(std::move(choice));
    }

    if (!(context && context->getStructureSelection().isArtifacts()))
    {
        PDFAppEditContentActionChoice artifact;
        artifact.id = QString::fromLatin1(CHOICE_ARTIFACT);
        artifact.title = Helper::tr("Artifact");
        artifact.iconName = QStringLiteral("artifact");
        artifact.isSeparatorBefore = true;
        choices.push_back(std::move(artifact));
    }

    PDFAppEditContentActionChoice more;
    more.id = QString::fromLatin1(CHOICE_MORE);
    more.title = Helper::tr("More Types…");
    more.isSeparatorBefore = true;
    choices.push_back(std::move(more));
    return choices;
}

std::vector<PDFContentNodeReference> PDFAppEditContentTagCards::getTagTargets(const PDFAppEditContentContext* context)
{
    if (!context)
    {
        return { };
    }
    if (context->getStructureSelection().isArtifacts())
    {
        return PDFAppEditContentTagCardsHelper::getArtifactNodes(context);
    }
    return context->getChangeableSelection();
}

std::vector<PDFContentNodeReference> PDFAppEditContentTagCards::getElementNodes(const PDFAppEditContentContext* context, size_t maximum)
{
    std::vector<PDFContentNodeReference> nodes;
    const std::optional<std::vector<PDFContentNodeId>> ids = getElementNodeIds(context);
    const PDFContentContainerPointer container = context ? context->getContainer() : nullptr;
    if (!ids || !container)
    {
        return nodes;
    }

    for (const PDFContentNodeId& id : *ids)
    {
        if (nodes.size() >= maximum)
        {
            break;
        }
        const PDFContentNodeReference reference{ container->getKey(), id };
        if (context->isNodeChangeable(reference))
        {
            nodes.push_back(reference);
        }
    }
    return nodes;
}

std::optional<bool> PDFAppEditContentTagCards::isElementContentOnPage(const PDFAppEditContentContext* context)
{
    const std::optional<std::vector<PDFContentNodeId>> ids = getElementNodeIds(context);
    return ids ? std::optional<bool>(!ids->empty()) : std::nullopt;
}

std::optional<std::vector<PDFContentNodeId>> PDFAppEditContentTagCards::getElementNodeIds(const PDFAppEditContentContext* context)
{
    const PDFContentStructureModelPointer model = PDFAppEditContentTagCardsHelper::getModel(context);
    const PDFContentContainerPointer container = context ? context->getContainer() : nullptr;
    const std::vector<PDFContentStructureElementId> elements = PDFAppEditContentTagCardsHelper::getElements(context, model.get());
    if (!model || !container || elements.empty() || !PDFAppEditContentTagCardsHelper::isPageEdited(context))
    {
        return std::nullopt;
    }

    // R26-1: never a classification of the page per selected element in the GUI thread. The content of the page the
    // service of the structure keeps (no walk at all), else - for a container within the bound of contract 8 - ONE walk
    // for all the elements (PDFContentTagging::getNodesOfElements); above the bound without the result of the job the
    // nodes are not known (the job of the service delivers, pageContentChanged follows)
    const PDFAppEditContentStructureService* service = qobject_cast<const PDFAppEditContentStructureService*>(context->getService(QString::fromLatin1(PDFAppEditContentServiceIds::STRUCTURE)));
    const PDFAppEditContentStructureTabService* tabService = qobject_cast<const PDFAppEditContentStructureTabService*>(service);
    const PDFContentTaggedPagePointer content = service ? service->getPageContent() : nullptr;
    const size_t bound = tabService ? tabService->getDirectNodesBound() : PDFContentTagging::MAXIMUM_DIRECT_NODES;
    if (content && content->container == container->getKey() && content->containerVersion == container->getVersion() && content->structureVersion == model->getVersion())
    {
        return PDFAppEditContentTagCardsHelper::getItemObjects(*content, *model, elements);
    }
    if (container->getNodeCount() <= bound)
    {
        return PDFContentTagging::getNodesOfElements(container.get(), model.get(), elements, true);
    }
    return std::nullopt;
}

quint64 PDFAppEditContentTagCards::getHeaderTextCount()
{
    return PDFAppEditContentTagCardsHelper::s_headerTextCount;
}

quint64 PDFAppEditContentTagCards::getHeaderItemPassCount()
{
    return PDFAppEditContentTagCardsHelper::s_headerItemPassCount;
}

std::vector<std::pair<QString, QString>> PDFAppEditContentTagCards::getLanguages()
{
    using Helper = PDFAppEditContentTagCardsHelper;

    // The common languages (the frame labels them "English (en-US)"); any BCP 47 tag may be typed
    return {
        { Helper::tr("English (en-US)"), QStringLiteral("en-US") },
        { Helper::tr("English (en-GB)"), QStringLiteral("en-GB") },
        { Helper::tr("German (de-DE)"), QStringLiteral("de-DE") },
        { Helper::tr("French (fr-FR)"), QStringLiteral("fr-FR") },
        { Helper::tr("Spanish (es-ES)"), QStringLiteral("es-ES") },
        { Helper::tr("Italian (it-IT)"), QStringLiteral("it-IT") },
        { Helper::tr("Portuguese (pt-BR)"), QStringLiteral("pt-BR") },
        { Helper::tr("Dutch (nl-NL)"), QStringLiteral("nl-NL") },
        { Helper::tr("Polish (pl-PL)"), QStringLiteral("pl-PL") },
        { Helper::tr("Czech (cs-CZ)"), QStringLiteral("cs-CZ") },
        { Helper::tr("Japanese (ja-JP)"), QStringLiteral("ja-JP") },
        { Helper::tr("Chinese (zh-CN)"), QStringLiteral("zh-CN") }
    };
}

// ---------------------------------------------------------------------------------------------------------------------
//  The service
// ---------------------------------------------------------------------------------------------------------------------

PDFAppEditContentTagService::PDFAppEditContentTagService(PDFAppEditContentContext* context, QObject* parent) :
    BaseClass(parent),
    PDFRetirable(this),
    m_context(context)
{
    if (!context)
    {
        return;
    }

    // The context and its children live longer than this service (it is deleted before them)
    PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::structureSelectionChanged, this, &PDFAppEditContentTagService::onStateChanged);
    PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::containerChanged, this, &PDFAppEditContentTagService::onStateChanged);
    PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::pageChanged, this, &PDFAppEditContentTagService::onStateChanged);
    PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::previewActiveChanged, this, &PDFAppEditContentTagService::onStateChanged);
    PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::sessionReplaced, this, &PDFAppEditContentTagService::onSessionReplaced);
    if (PDFAppEditContentSelection* selection = context->getSelection())
    {
        PDFDeferredDeletion::connect(selection, &PDFAppEditContentSelection::changed, this, &PDFAppEditContentTagService::onSelectionChanged);
    }
    if (PDFAppEditContentOptions* options = context->getOptions())
    {
        PDFDeferredDeletion::connect(options, &PDFAppEditContentOptions::changed, this, &PDFAppEditContentTagService::onOptionChanged);
    }
    if (PDFAppEditContentStructureService* structure = qobject_cast<PDFAppEditContentStructureService*>(context->getService(QString::fromLatin1(PDFAppEditContentServiceIds::STRUCTURE))))
    {
        PDFDeferredDeletion::connect(structure, &PDFAppEditContentStructureService::pageContentChanged, this, &PDFAppEditContentTagService::onStateChanged);
    }
    connectSession();
}

PDFAppEditContentTagService::~PDFAppEditContentTagService() = default;

PDFAppEditContentTagService* PDFAppEditContentTagService::find(const PDFAppEditContentContext* context)
{
    return context ? qobject_cast<PDFAppEditContentTagService*>(context->getService(QString::fromLatin1(PDFAppEditContentTagCards::SERVICE_ID))) : nullptr;
}

void PDFAppEditContentTagService::retire()
{
    // The end of the tool: the queued work goes, the menu is retired with this object (its owner), the status text goes
    m_isUpdateQueued = false;
    m_outlines.clear();
    m_menu = nullptr;
    if (m_context && !m_statusText.isEmpty() && !PDFDeferredDeletion::isRetired(m_context.data()))
    {
        m_statusText.clear();
        m_context->setPartStatusText(QString::fromLatin1(PDFAppEditContentTagCards::STATUS_PART), QString(), false);
    }
}

void PDFAppEditContentTagService::connectSession()
{
    if (PDFContentEditSession* session = m_context ? m_context->getSession() : nullptr)
    {
        PDFDeferredDeletion::connect(session, &PDFContentEditSession::modelChanged, this, &PDFAppEditContentTagService::onStateChanged);
        PDFDeferredDeletion::connect(session, &PDFContentEditSession::structureLoaded, this, &PDFAppEditContentTagService::onStateChanged);
    }
}

void PDFAppEditContentTagService::onSessionReplaced()
{
    // A menu of the old session names its nodes: it goes
    closeMenu();
    connectSession();
    scheduleUpdate(false);
}

void PDFAppEditContentTagService::onStateChanged()
{
    scheduleUpdate(false);
}

void PDFAppEditContentTagService::onSelectionChanged()
{
    scheduleUpdate(true);
}

void PDFAppEditContentTagService::onOptionChanged(const QString& name)
{
    // The tab Structure became the current one: the notice of a selected object, which is not tagged, is shown then
    if (name == QLatin1StringView(PDFAppEditContentOptions::LEFT_TAB))
    {
        scheduleUpdate(true);
    }
}

void PDFAppEditContentTagService::scheduleUpdate(bool isSelectionChanged)
{
    m_isSelectionChangeQueued = m_isSelectionChangeQueued || isSelectionChanged;
    if (m_isUpdateQueued || !m_context || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // From the event loop, once per turn: the notices of the tool hide an event notice at the change of the selection
    // in their own slot - the notice of this file is shown after them
    m_isUpdateQueued = true;
    QMetaObject::invokeMethod(this, &PDFAppEditContentTagService::onQueuedUpdate, Qt::QueuedConnection);
}

void PDFAppEditContentTagService::onQueuedUpdate()
{
    if (!m_isUpdateQueued || PDFDeferredDeletion::isRetired(this) || !m_context)
    {
        return;
    }

    m_isUpdateQueued = false;
    const bool isSelectionChanged = std::exchange(m_isSelectionChangeQueued, false);
    QPointer<PDFAppEditContentTagService> guard(this);

    // Each step calls foreign code last (the overlay, the notices, the status bar): checked after each
    updateOutlines();
    if (!guard || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }
    updateNotice(isSelectionChanged);
    if (!guard || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }
    updateStatusText();
}

void PDFAppEditContentTagService::updateOutlines()
{
    std::vector<QRectF> outlines;
    PDFAppEditContentContext* context = m_context.data();
    const PDFAppEditContentStructureSelection& selection = context->getStructureSelection();
    const PDFContentContainerPointer container = context->getContainer();
    if (!selection.isEmpty() && container && !context->isPreviewActive() && PDFAppEditContentTagCardsHelper::isPageEdited(context))
    {
        // The content of the selected tags with their descendants (the decision of the coordinator: an element with
        // child elements only would show nothing otherwise), or of the artifacts; the boxes of the frame of the selection
        std::vector<PDFContentNodeId> objects;
        if (selection.isArtifacts())
        {
            const PDFContentTaggedPagePointer content = PDFAppEditContentStructureService::getPageContentOf(context);
            if (content && content->container == container->getKey())
            {
                objects = content->getArtifactObjects();
            }
        }
        else
        {
            for (const PDFContentNodeReference& node : PDFAppEditContentTagCards::getElementNodes(context, PDFAppEditContentTagCards::MAXIMUM_OUTLINES))
            {
                objects.push_back(node.node);
            }
        }

        for (const PDFContentNodeId& object : objects)
        {
            if (outlines.size() >= PDFAppEditContentTagCards::MAXIMUM_OUTLINES)
            {
                break;
            }
            const QRectF box = PDFAppEditContentGeometryHelper::getNodeBoundingBox(*container, object);
            if (!box.isNull())
            {
                outlines.push_back(box);
            }
        }
    }

    if (outlines != m_outlines)
    {
        m_outlines = std::move(outlines);

        // The last call of this step: the overlay repaints
        Q_EMIT outlinesChanged();
    }
}

void PDFAppEditContentTagService::updateNotice(bool isSelectionChanged)
{
    // The event notice of the frame -structure-tag-selection: the tab Structure is the current one and a selected
    // object is not tagged (an object the core finds in no regular sequence and in no artifact)
    PDFAppEditContentContext* context = m_context.data();
    const PDFAppEditContentOptions* options = context->getOptions();
    const PDFAppEditContentSelection* selection = context->getSelection();
    const bool isStructureTab = options && options->getValue(QString::fromLatin1(PDFAppEditContentOptions::LEFT_TAB)).toString() == QLatin1StringView(PDFAppEditContentTabEntry::TAB_STRUCTURE);
    const PDFContentStructureModelPointer model = PDFAppEditContentTagCardsHelper::getModel(context);
    const PDFContentContainerPointer container = context->getContainer();

    bool hasNotTagged = false;
    bool isSingleObject = true;
    if (isStructureTab && selection && !selection->isEmpty() && model && container && !context->isPreviewActive() && PDFAppEditContentTagCardsHelper::isPageEdited(context))
    {
        // Bounded by the inspected nodes of the cards
        const std::vector<PDFAppEditContentCardTools::SelectedNode> nodes = PDFAppEditContentCardTools::getSelectedNodes(context);
        isSingleObject = nodes.size() == 1;
        for (const PDFAppEditContentCardTools::SelectedNode& node : nodes)
        {
            if (PDFContentTagging::getTagOfNode(container.get(), model.get(), node.reference.node).kind == PDFContentNodeTag::Kind::NotTagged)
            {
                hasNotTagged = true;
                break;
            }
        }
    }
    if (isStructureTab && selection && !selection->isEmpty() && !model)
    {
        // The notice needs the model: asked for, the update comes again with structureLoaded
        PDFAppEditContentTagCardsHelper::ensureModel(context);
    }

    if (hasNotTagged && isSelectionChanged)
    {
        PDFAppEditContentNoticeRequest request;
        request.id = QString::fromLatin1(PDFAppEditContentTagCards::NOT_TAGGED_NOTICE);
        request.kind = PDFAppEditContentNoticeRequest::Kind::Event;
        request.severity = PDFAppEditContentNoticeRequest::Severity::Warning;
        request.title = PDFAppEditContentTagCardsHelper::tr("Not tagged");
        // The frame shows one selected object; of more objects the first one, which is not tagged, ends the search
        request.text = isSingleObject ? PDFAppEditContentTagCardsHelper::tr("This object is not in the structure tree, so a screen reader skips it. Tag it, or mark it as an artifact if it is decoration.")
                                      : PDFAppEditContentTagCardsHelper::tr("At least one of the selected objects is not in the structure tree, so a screen reader skips it. Tag it, or mark it as an artifact if it is decoration.");

        // The last call of this step
        context->showNotice(request);
    }
    else if (!hasNotTagged)
    {
        // Tagged by a command meanwhile: the notice does not say a false thing (the last call of this step)
        context->hideNotice(QString::fromLatin1(PDFAppEditContentTagCards::NOT_TAGGED_NOTICE));
    }
}

void PDFAppEditContentTagService::updateStatusText()
{
    // The frames -structure-tag-selection (a selection, which is not tagged, while the tab Structure is current) and
    // -structure-artifact (the row Artifacts selected)
    PDFAppEditContentContext* context = m_context.data();
    QString text;
    if (context->getStructureSelection().isArtifacts())
    {
        text = PDFAppEditContentTagCardsHelper::tr("Artifacts are outside the structure tree · a screen reader skips them");
    }
    else
    {
        const PDFAppEditContentOptions* options = context->getOptions();
        const bool isStructureTab = options && options->getValue(QString::fromLatin1(PDFAppEditContentOptions::LEFT_TAB)).toString() == QLatin1StringView(PDFAppEditContentTabEntry::TAB_STRUCTURE);
        const PDFContentStructureModelPointer model = PDFAppEditContentTagCardsHelper::getModel(context);
        const PDFContentContainerPointer container = context->getContainer();
        if (isStructureTab && model && container && PDFAppEditContentTagCardsHelper::isPageEdited(context))
        {
            bool isTruncated = false;
            const std::vector<PDFAppEditContentCardTools::SelectedNode> nodes = PDFAppEditContentCardTools::getSelectedNodes(context, &isTruncated);
            bool isAllNotTagged = !nodes.empty();
            for (const PDFAppEditContentCardTools::SelectedNode& node : nodes)
            {
                isAllNotTagged = isAllNotTagged && PDFContentTagging::getTagOfNode(container.get(), model.get(), node.reference.node).kind == PDFContentNodeTag::Kind::NotTagged;
            }
            if (isAllNotTagged && nodes.size() == 1 && !isTruncated)
            {
                text = PDFAppEditContentTagCardsHelper::tr("%1 is not tagged · choose a tag or mark it as an artifact").arg(PDFAppEditContentTagCardsHelper::getNodeName(context, nodes.front().reference));
            }
            else if (isAllNotTagged)
            {
                // More objects (the count of the selection, also beyond the inspected ones)
                const int count = context->getSelection() ? context->getSelection()->getCount() : int(nodes.size());
                text = PDFAppEditContentTagCardsHelper::tr("%Ln objects are not tagged · choose a tag or mark them as artifacts", nullptr, count);
            }
        }
    }

    if (text != m_statusText)
    {
        // The last call: the status bar is foreign code
        m_statusText = text;
        context->setPartStatusText(QString::fromLatin1(PDFAppEditContentTagCards::STATUS_PART), text, false);
    }
}

QMenu* PDFAppEditContentTagService::createMenu(const QString& objectName)
{
    // One menu at a time: the open one is closed and retired first (this is never called inside of its signal - a
    // choice runs from the event loop)
    closeMenu();
    if (!m_context || PDFDeferredDeletion::isRetired(this))
    {
        return nullptr;
    }

    QWidget* dialogParent = m_context->getDialogParent();
    QMenu* menu = new QMenu(dialogParent ? dialogParent->window() : nullptr);
    menu->setObjectName(objectName);

    // Parented to the window, the menu belongs to this object: the end of the tool retires it
    PDFDeferredDeletion::setOwner(menu, this);
    if (dialogParent)
    {
        menu->setLayoutDirection(dialogParent->layoutDirection());
    }
    return menu;
}

QMenu* PDFAppEditContentTagService::showMenu(QMenu* menu, const QPoint& globalPosition)
{
    if (!menu)
    {
        return nullptr;
    }
    if (menu->actions().isEmpty())
    {
        PDFDeferredDeletion::retire(menu);
        return nullptr;
    }

    // Only a request in the slot (Qt reads the menu after triggered): the choice runs from the event loop
    connect(menu, &QMenu::triggered, this, &PDFAppEditContentTagService::onMenuTriggered);
    m_menu = menu;
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->popup(globalPosition);
    return menu;
}

void PDFAppEditContentTagService::closeMenu()
{
    if (m_menu)
    {
        QMenu* menu = m_menu.data();
        m_menu = nullptr;
        menu->close();
        PDFDeferredDeletion::retire(menu);
    }
}

QMenu* PDFAppEditContentTagService::openTagAsMenu(const QPoint& globalPosition)
{
    return showMenu(createTagAsMenu(), globalPosition);
}

QMenu* PDFAppEditContentTagService::openTagAsMenu(const QWidget* anchor)
{
    // Its leading edge at the leading edge of the button, 4 px below it (frame -structure-tag-selection; mirrored in a
    // right-to-left layout, where QMenu::popup does not mirror a position that is not the pointer's - R27-8)
    QMenu* menu = createTagAsMenu();
    return showMenu(menu, (menu && anchor) ? PDFAppEditContentTagCards::getMenuPosition(anchor, menu->sizeHint()) : QPoint());
}

QPoint PDFAppEditContentTagCards::getMenuPosition(const QWidget* anchor, const QSize& menuSize)
{
    const int top = anchor->height() + MENU_GAP;
    if (anchor->isRightToLeft())
    {
        return anchor->mapToGlobal(QPoint(anchor->width(), top)) - QPoint(menuSize.width(), 0);
    }
    return anchor->mapToGlobal(QPoint(0, top));
}

QMenu* PDFAppEditContentTagService::createTagAsMenu()
{
    QMenu* menu = createMenu(QStringLiteral("editContentTagAsMenu"));
    if (!menu)
    {
        return nullptr;
    }

    // The rows of the action TAG_AS (the same as the submenu Tag as of the context menu)
    const PDFAppEditContentRegistry* registry = m_context->getRegistry();
    const PDFAppEditContentActionEntry* entry = registry ? registry->findAction(QString::fromLatin1(PDFAppEditContentActionIds::TAG_AS)) : nullptr;
    const bool isEnabled = entry && entry->isEnabled(m_context);
    for (const PDFAppEditContentActionChoice& choice : PDFAppEditContentTagCards::getTagAsChoices(m_context))
    {
        if (choice.isSeparatorBefore && !menu->isEmpty())
        {
            menu->addSeparator();
        }
        QAction* action = menu->addAction(choice.iconName.isEmpty() ? QIcon() : PDFThemeIcons::getIcon(choice.iconName), choice.title);
        action->setObjectName(QStringLiteral("editContentTagAs-") + choice.id);
        action->setData(choice.id);
        action->setEnabled(isEnabled && choice.isEnabled);
    }
    return menu;
}

QMenu* PDFAppEditContentTagService::openMoreTypesMenu(const QPoint& globalPosition)
{
    QMenu* menu = createMenu(QStringLiteral("editContentTagTypesMenu"));
    if (!menu)
    {
        return nullptr;
    }

    // Every offered type (zadani.md 2.9: built from the rows of the menus that exist), grouped by its category with a
    // separator between two groups
    std::optional<PDFContentStructureTypeInfo::Category> lastCategory;
    for (const PDFContentStructureTypeInfo& info : PDFContentStructureTypes::getOfferedTypes())
    {
        if (lastCategory && *lastCategory != info.category)
        {
            menu->addSeparator();
        }
        lastCategory = info.category;
        QAction* action = menu->addAction(PDFThemeIcons::getIcon(QStringLiteral("structure-tag")), PDFContentStructureTypes::getMenuText(info.name));
        action->setObjectName(QStringLiteral("editContentTagType-") + QString::fromLatin1(info.name));
        action->setData(QString::fromLatin1(PDFAppEditContentTagCards::CHOICE_TYPE_PREFIX) + QString::fromLatin1(info.name));
    }
    return showMenu(menu, globalPosition);
}

void PDFAppEditContentTagService::onMenuTriggered(QAction* action)
{
    // Only the request: the action runs from the event loop (it checks its state again then)
    if (action && m_context)
    {
        m_context->triggerAction(QString::fromLatin1(PDFAppEditContentActionIds::TAG_AS), action->data().toString());
    }
}

// ---------------------------------------------------------------------------------------------------------------------
//  The outline of a selected tag or of the artifacts (the layer Markers of the scene)
// ---------------------------------------------------------------------------------------------------------------------

/// The content of the structure selection outlined on the canvas (frames -structure, -structure-artifact: 1.5 px
/// bg/accent, 6 % fill, no handles). A permanent item, which accepts no events; it draws the boxes of the service.
/// data(DATA_BOXES) gives the boxes to the tests.
class PDFAppEditContentTagOutlineItem : public QGraphicsItem
{
public:
    static constexpr int DATA_ID = 0;       ///< "editContentTagOutline"
    static constexpr int DATA_BOXES = 1;    ///< QVariantList of QRectF
    static constexpr qreal MARGIN_PIXELS = 4.0;

    explicit PDFAppEditContentTagOutlineItem(PDFAppEditContentContext* context, PDFAppEditContentScene* scene) :
        m_context(context),
        m_scene(scene)
    {
        setAcceptedMouseButtons(Qt::NoButton);
        setAcceptHoverEvents(false);
        setFlag(QGraphicsItem::ItemIsFocusable, false);
        setData(DATA_ID, QStringLiteral("editContentTagOutline"));
    }

    virtual ~PDFAppEditContentTagOutlineItem() override;

    virtual QRectF boundingRect() const override { return m_boundingRect; }

    virtual void paint(QPainter* painter, const QStyleOptionGraphicsItem* option, QWidget* widget) override
    {
        Q_UNUSED(option);
        Q_UNUSED(widget);
        if (m_boxes.empty() || (m_context && m_context->isPreviewActive()))
        {
            return;
        }

        // In the coordinates of the device: 1.5 px at every zoom
        PDFThemeManager* theme = PDFThemeManager::getInstance();
        const QTransform world = painter->worldTransform();
        PDFPainterStateGuard guard(painter);
        painter->resetTransform();
        painter->setRenderHint(QPainter::Antialiasing, true);
        QColor fill = theme->getColor(PDFThemeColors::BgAccent);
        fill.setAlphaF(0.06f);
        painter->setPen(QPen(theme->getColor(PDFThemeColors::BgAccent), 1.5));
        painter->setBrush(fill);
        for (const QRectF& box : m_boxes)
        {
            painter->drawRect(world.mapRect(box));
        }
    }

    void refresh()
    {
        const PDFAppEditContentTagService* service = PDFAppEditContentTagService::find(m_context.data());
        std::vector<QRectF> boxes = service ? service->getOutlines() : std::vector<QRectF>();
        QRectF bounds;
        QVariantList data;
        for (const QRectF& box : boxes)
        {
            bounds = bounds.united(box);
            data << box;
        }
        const qreal margin = MARGIN_PIXELS * (m_scene ? m_scene->getPixelSize() : 1.0);

        prepareGeometryChange();
        m_boxes = std::move(boxes);
        m_boundingRect = bounds.isNull() ? QRectF() : bounds.adjusted(-margin, -margin, margin, margin);
        setData(DATA_BOXES, data);
        update();
    }

    /// The link, which refreshes the item (a child of the scene); the item forgets it in its destructor
    QPointer<QObject> m_link;

private:
    QPointer<PDFAppEditContentContext> m_context;
    QPointer<PDFAppEditContentScene> m_scene;
    std::vector<QRectF> m_boxes;
    QRectF m_boundingRect;
};

/// The link of the outline to the service (the item is no QObject)
class PDFAppEditContentTagOutlineLink : public QObject
{
public:
    explicit PDFAppEditContentTagOutlineLink(PDFAppEditContentTagOutlineItem* item, PDFAppEditContentContext* context, QObject* parent) :
        QObject(parent),
        m_item(item)
    {
        if (PDFAppEditContentTagService* service = PDFAppEditContentTagService::find(context))
        {
            PDFDeferredDeletion::connect(service, &PDFAppEditContentTagService::outlinesChanged, this, &PDFAppEditContentTagOutlineLink::onChanged);
        }
    }

    void forgetItem() { m_item = nullptr; }

private:
    void onChanged()
    {
        if (m_item)
        {
            m_item->refresh();
        }
    }

    PDFAppEditContentTagOutlineItem* m_item = nullptr;
};

PDFAppEditContentTagOutlineItem::~PDFAppEditContentTagOutlineItem()
{
    if (PDFAppEditContentTagOutlineLink* link = static_cast<PDFAppEditContentTagOutlineLink*>(m_link.data()))
    {
        link->forgetItem();
    }
}

// ---------------------------------------------------------------------------------------------------------------------
//  The card Tag (Tag, Table, Content of the tag, Actions; frames -structure, -structure-move)
// ---------------------------------------------------------------------------------------------------------------------

class PDFAppEditContentTagCard : public PDFAppEditContentCard
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentTagCard)

public:
    using Helper = PDFAppEditContentTagCardsHelper;

    /// The text fields of the card
    enum class Field
    {
        AlternateText,
        ActualText,
        Title,
        Language,
        Count
    };

    explicit PDFAppEditContentTagCard(PDFAppEditContentContext* context, QWidget* parent) :
        PDFAppEditContentCard(context, QLatin1String(PDFAppEditContentCardIds::TAG), parent)
    {
        // Tag: the header with the tag "Structure"; Type, Alternate text, Actual text, Title, Language
        m_tagSection = addSection(tr("Tag"), QStringLiteral("tag"));
        m_tagSection->setBadgeText(tr("Structure"));
        QVBoxLayout* layout = nullptr;
        QWidget* tag = PDFAppEditContentCardTools::createColumn(m_tagSection, &layout);
        m_type = new PDFComboBox(tag);
        m_type->setObjectName(QStringLiteral("editContentTagType"));
        m_type->setAccessibleName(tr("Type"));
        m_type->setCompact(true);
        layout->addWidget(PDFAppEditContentCardTools::createFieldRow(tr("Type"), m_type, tag, Helper::COMBO_WIDTH));

        m_fields[size_t(Field::AlternateText)] = createTextField(QStringLiteral("editContentTagAlternateText"));
        m_fields[size_t(Field::ActualText)] = createTextField(QStringLiteral("editContentTagActualText"));
        m_fields[size_t(Field::Title)] = createTextField(QStringLiteral("editContentTagTitle"));
        layout->addWidget(Helper::createLabeledField(tr("Alternate text"), m_fields[size_t(Field::AlternateText)].edit, tr("Read aloud instead of the content (Alt)."), tag));
        layout->addWidget(Helper::createLabeledField(tr("Actual text"), m_fields[size_t(Field::ActualText)].edit, tr("Replaces the content for copy and search (ActualText)."), tag));
        layout->addWidget(Helper::createLabeledField(tr("Title"), m_fields[size_t(Field::Title)].edit, QString(), tag));

        // Language: an editable combo (the languages of the frame; any tag may be typed)
        m_language = new PDFComboBox(tag);
        m_language->setObjectName(QStringLiteral("editContentTagLanguage"));
        m_language->setAccessibleName(tr("Language"));
        m_language->setCompact(true);
        m_language->setEditable(true);
        m_language->setInsertPolicy(QComboBox::NoInsert);
        for (const auto& [text, value] : PDFAppEditContentTagCards::getLanguages())
        {
            m_language->addItem(text, value);
        }
        m_fields[size_t(Field::Language)].edit = m_language->lineEdit();
        layout->addWidget(PDFAppEditContentCardTools::createFieldRow(tr("Language"), m_language, tag, Helper::COMBO_WIDTH));
        m_tagSection->setContentWidget(tag);

        // The group Table (zadani.md 12.8; no frame): Scope (TH only), Headers, Row span, Column span
        m_tableSection = addSection(tr("Table"), QStringLiteral("table"));
        QVBoxLayout* tableLayout = nullptr;
        QWidget* table = PDFAppEditContentCardTools::createColumn(m_tableSection, &tableLayout);
        m_scope = new PDFComboBox(table);
        m_scope->setObjectName(QStringLiteral("editContentTagScope"));
        m_scope->setAccessibleName(tr("Scope"));
        m_scope->setCompact(true);
        m_scope->addItem(tr("None"), int(PDFContentTableAttributes::Scope::None));
        m_scope->addItem(tr("Row"), int(PDFContentTableAttributes::Scope::Row));
        m_scope->addItem(tr("Column"), int(PDFContentTableAttributes::Scope::Column));
        m_scope->addItem(tr("Both"), int(PDFContentTableAttributes::Scope::Both));
        m_scopeRow = PDFAppEditContentCardTools::createFieldRow(tr("Scope"), m_scope, table, Helper::COMBO_WIDTH);
        tableLayout->addWidget(m_scopeRow);
        m_headersLabel = PDFAppEditContentCardTools::createLabel(tr("Headers"), PDFThemeFonts::Role::SmallMedium, PDFThemeColors::TextSecondary, table);
        tableLayout->addWidget(m_headersLabel);
        m_headers = new QWidget(table);
        m_headers->setObjectName(QStringLiteral("editContentTagHeaders"));
        m_headersLayout = new QVBoxLayout(m_headers);
        m_headersLayout->setContentsMargins(0, 0, 0, 0);
        m_headersLayout->setSpacing(4);
        tableLayout->addWidget(m_headers);
        m_headersNote = PDFAppEditContentCardTools::createNote(tr("The table has no header cell."), table);
        m_headersNote->setObjectName(QStringLiteral("editContentTagHeadersNote"));
        tableLayout->addWidget(m_headersNote);
        m_rowSpan = createSpinBox(QStringLiteral("editContentTagRowSpan"), table);
        m_columnSpan = createSpinBox(QStringLiteral("editContentTagColumnSpan"), table);
        tableLayout->addWidget(PDFAppEditContentCardTools::createFieldRow(tr("Row span"), m_rowSpan, table));
        tableLayout->addWidget(PDFAppEditContentCardTools::createFieldRow(tr("Column span"), m_columnSpan, table));
        m_tableSection->setContentWidget(table);

        // Content of the tag: the counts of the frame; the rows of the objects when expanded
        m_contentSection = addSection(tr("Content of the tag"), QStringLiteral("content"));
        QVBoxLayout* contentLayout = nullptr;
        QWidget* content = PDFAppEditContentCardTools::createColumn(m_contentSection, &contentLayout);
        contentLayout->setSpacing(0);
        m_onPage = createValue(QStringLiteral("editContentTagOnPage"), content);
        m_childTags = createValue(QStringLiteral("editContentTagChildTags"), content);
        contentLayout->addWidget(Helper::createKeyValueRow(tr("On this page"), m_onPage, content));
        contentLayout->addWidget(Helper::createKeyValueRow(tr("Child tags"), m_childTags, content));
        m_otherPages = PDFAppEditContentCardTools::createNote(tr("Content on other pages"), content);
        m_otherPages->setObjectName(QStringLiteral("editContentTagOtherPages"));
        contentLayout->addWidget(m_otherPages);
        m_contentSection->setContentWidget(content);
        m_rows = new QWidget(m_contentSection);
        m_rows->setObjectName(QStringLiteral("editContentTagRows"));
        m_rowsLayout = new QVBoxLayout(m_rows);
        m_rowsLayout->setContentsMargins(0, 0, 0, 0);
        m_rowsLayout->setSpacing(2);
        m_contentSection->setExpandedWidget(m_rows);

        // Actions: Select on Page, Remove Tag on its own line
        m_actionSection = addSection(tr("Actions"), QStringLiteral("actions"));
        QVBoxLayout* actionLayout = nullptr;
        QWidget* actions = PDFAppEditContentCardTools::createColumn(m_actionSection, &actionLayout);
        m_selectOnPage = new QPushButton(tr("Select on Page"), actions);
        m_selectOnPage->setObjectName(QStringLiteral("editContentTagSelectOnPage"));
        m_selectOnPage->setIcon(PDFThemeIcons::getIcon(QStringLiteral("select-all")));
        m_remove = new QPushButton(tr("Remove Tag"), actions);
        m_remove->setObjectName(QStringLiteral("editContentTagRemove"));
        m_remove->setIcon(PDFThemeIcons::getIcon(QStringLiteral("trash")));
        actionLayout->addWidget(m_selectOnPage, 0, Qt::AlignLeft);
        actionLayout->addWidget(m_remove, 0, Qt::AlignLeft);
        m_actionSection->setContentWidget(actions);

        connect(m_type, &PDFComboBox::activated, this, &PDFAppEditContentTagCard::onTypeActivated);
        connect(m_language, &PDFComboBox::activated, this, &PDFAppEditContentTagCard::onLanguageActivated);
        connect(m_scope, &PDFComboBox::activated, this, &PDFAppEditContentTagCard::onScopeActivated);
        connect(m_rowSpan, &PDFSpinBox::valueEntered, this, &PDFAppEditContentTagCard::onRowSpanEntered);
        connect(m_columnSpan, &PDFSpinBox::valueEntered, this, &PDFAppEditContentTagCard::onColumnSpanEntered);
        connect(m_selectOnPage, &QPushButton::clicked, this, &PDFAppEditContentTagCard::onSelectOnPageClicked);
        connect(m_remove, &QPushButton::clicked, this, &PDFAppEditContentTagCard::onRemoveClicked);
        connect(m_fields[size_t(Field::AlternateText)].edit, &QLineEdit::editingFinished, this, &PDFAppEditContentTagCard::onAlternateTextFinished);
        connect(m_fields[size_t(Field::ActualText)].edit, &QLineEdit::editingFinished, this, &PDFAppEditContentTagCard::onActualTextFinished);
        connect(m_fields[size_t(Field::Title)].edit, &QLineEdit::editingFinished, this, &PDFAppEditContentTagCard::onTitleFinished);
        connect(m_fields[size_t(Field::Language)].edit, &QLineEdit::editingFinished, this, &PDFAppEditContentTagCard::onLanguageFinished);
        for (const TextField& field : m_fields)
        {
            // The card owns its fields: Esc restores a typed text (before the Esc of the tool, which would end it)
            field.edit->installEventFilter(this);
        }

        // R26-3: the editable combo Language has the focus itself (its line edit is its focus proxy) and gives
        // ShortcutOverride and the key press to the line edit by direct calls, which pass no filter of the line edit -
        // the combo is watched as well
        m_language->installEventFilter(this);

        if (context)
        {
            // The context lives longer than the card (a part): the connections are cut by the retire of the card
            PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::structureSelectionChanged, this, &PDFAppEditContentTagCard::onStructureSelectionChanged);
            PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::editingAboutToStop, this, &PDFAppEditContentTagCard::onEditingAboutToStop);
            PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::sessionReplaced, this, &PDFAppEditContentTagCard::onSessionReplaced);
            if (PDFAppEditContentStructureService* structure = qobject_cast<PDFAppEditContentStructureService*>(context->getService(QString::fromLatin1(PDFAppEditContentServiceIds::STRUCTURE))))
            {
                PDFDeferredDeletion::connect(structure, &PDFAppEditContentStructureService::pageContentChanged, this, &PDFAppEditContentTagCard::scheduleUpdate);
            }
        }
        connectSession();
    }

    virtual void updateCard() override
    {
        m_isUpdateQueued = false;
        PDFAppEditContentContext* context = getContext();
        const PDFContentStructureModelPointer model = Helper::getModel(context);
        const std::vector<PDFContentStructureElementId> elements = Helper::getElements(context, model.get());
        if (!context || !model || elements.empty())
        {
            return;
        }

        if (elements != m_fieldElements)
        {
            // The fields belong to other elements now: a text typed for the old ones was committed when the selection
            // changed (onStructureSelectionChanged); what is left is forgotten
            for (TextField& field : m_fields)
            {
                field.edit->setModified(false);
            }
        }
        m_fieldElements = elements;
        m_model = model;
        const bool isEditing = context->isEditingAllowed();

        // Type: every offered type with its bare name; the type of the element, when it is not offered
        PDFAppEditContentMixedValue<QByteArray> type;
        PDFAppEditContentMixedValue<std::optional<QString>> texts[size_t(Field::Count)];
        for (const PDFContentStructureElementId id : elements)
        {
            const PDFContentStructureElement* element = model->getElement(id);
            type.add(element->type);
            texts[size_t(Field::AlternateText)].add(element->alternateText);
            texts[size_t(Field::ActualText)].add(element->actualText);
            texts[size_t(Field::Title)].add(element->title);
            texts[size_t(Field::Language)].add(element->language);
        }
        fillTypeCombo(*model->getElement(elements.back()), type.isMixed());

        // The text fields (a field with the focus and a typed text is left alone: it would lose the typing)
        for (size_t i = 0; i < size_t(Field::Count); ++i)
        {
            TextField& field = m_fields[i];
            const bool isMixed = texts[i].isMixed();
            const QString value = (!isMixed && texts[i].getValue() && *texts[i].getValue()) ? **texts[i].getValue() : QString();
            if (!(field.edit->hasFocus() && field.edit->isModified()))
            {
                field.shown = value;
                if (Field(i) == Field::Language)
                {
                    setLanguageValue(value);
                }
                else
                {
                    field.edit->setText(value);
                }
                field.edit->setPlaceholderText(isMixed ? tr("Mixed") : QString());
                field.edit->setModified(false);
            }
            field.edit->setReadOnly(!isEditing);
        }
        m_type->setEnabled(isEditing);
        m_language->setEnabled(isEditing);

        updateTable(*model, elements, isEditing);
        updateContent(context, *model, elements);
        m_selectOnPage->setEnabled(!PDFAppEditContentTagCards::getElementNodes(context, 1).empty());
        m_remove->setEnabled(isEditing);
    }

    /// The typed texts (not confirmed) are given to the elements the fields were filled for (before Undo, Apply, a
    /// switch of the page or of the tool); executed now - ONE SetTagProperties of all of them
    virtual void commitPendingEdit() override
    {
        commitFields(false);
    }

    /// The typed texts are forgotten: the fields show the values of the elements again
    virtual void discardPendingEdit() override
    {
        for (TextField& field : m_fields)
        {
            if (field.edit->isModified())
            {
                restoreField(field);
            }
        }
    }

    virtual QString getFocusStatusText(const QWidget* focused) const override
    {
        const PDFContentStructureModelPointer model = Helper::getModel(getContext());
        const PDFContentStructureElement* element = model && !m_fieldElements.empty() ? model->getElement(m_fieldElements.back()) : nullptr;
        const QString type = element && m_fieldElements.size() == 1 ? Helper::getTypeText(*element) : QString();
        if (Helper::isFocusIn(focused, m_fields[size_t(Field::AlternateText)].edit))
        {
            return Helper::getFieldStatusText(tr("Alternate text"), type, tr("read aloud instead of the content · Enter applies, Esc restores"));
        }
        if (Helper::isFocusIn(focused, m_fields[size_t(Field::ActualText)].edit))
        {
            return Helper::getFieldStatusText(tr("Actual text"), type, tr("replaces the content for copy and search · Enter applies, Esc restores"));
        }
        if (Helper::isFocusIn(focused, m_fields[size_t(Field::Title)].edit))
        {
            return Helper::getFieldStatusText(tr("Title"), type, tr("the title of the tag · Enter applies, Esc restores"));
        }
        if (Helper::isFocusIn(focused, m_language))
        {
            return Helper::getFieldStatusText(tr("Language"), type, tr("choose a language or type its code (en-US)"));
        }
        if (Helper::isFocusIn(focused, m_type))
        {
            return Helper::getFieldStatusText(tr("Type"), type, tr("the structure type; the content on the page does not change"));
        }
        if (Helper::isFocusIn(focused, m_tableSection))
        {
            return Helper::getFieldStatusText(tr("Table attributes"), type, tr("for a screen reader"));
        }
        return QString();
    }

protected:
    virtual bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (event->type() == QEvent::ShortcutOverride || event->type() == QEvent::KeyPress)
        {
            const QKeyEvent* keyEvent = static_cast<const QKeyEvent*>(event);
            if (keyEvent->key() == Qt::Key_Escape && keyEvent->modifiers() == Qt::NoModifier)
            {
                for (TextField& field : m_fields)
                {
                    const bool isWatched = field.edit == watched || (watched == m_language && field.edit == m_language->lineEdit());
                    if (isWatched && field.edit->isModified())
                    {
                        // Esc restores the field (the shortcut Esc of the tool does not take it: the override is accepted)
                        event->accept();
                        if (event->type() == QEvent::KeyPress)
                        {
                            restoreField(field);
                        }
                        return true;
                    }
                }
            }
        }
        return PDFAppEditContentCard::eventFilter(watched, event);
    }

private:
    /// A text field and the value it was filled with (an unchanged value is no command)
    struct TextField
    {
        QLineEdit* edit = nullptr;
        QString shown;
    };

    TextField createTextField(const QString& name)
    {
        TextField field;
        PDFLineEdit* edit = new PDFLineEdit(this);
        edit->setObjectName(name);
        field.edit = edit;
        return field;
    }

    PDFSpinBox* createSpinBox(const QString& name, QWidget* parent)
    {
        PDFSpinBox* spin = new PDFSpinBox(parent);
        spin->setObjectName(name);
        spin->setRange(1, int(PDFContentStructureModel::MAXIMUM_SPAN));
        return spin;
    }

    static PDFLabel* createValue(const QString& name, QWidget* parent)
    {
        PDFLabel* label = PDFAppEditContentCardTools::createLabel(QString(), PDFThemeFonts::Role::SmallMedium, PDFThemeColors::TextPrimary, parent);
        label->setObjectName(name);
        return label;
    }

    void connectSession()
    {
        PDFAppEditContentContext* context = getContext();
        if (PDFContentEditSession* session = context ? context->getSession() : nullptr)
        {
            PDFDeferredDeletion::connect(session, &PDFContentEditSession::modelChanged, this, &PDFAppEditContentTagCard::onModelChanged);
            PDFDeferredDeletion::connect(session, &PDFContentEditSession::structureLoaded, this, &PDFAppEditContentTagCard::scheduleUpdate);
        }
    }

    void onSessionReplaced()
    {
        // The elements of the fields are numbers of the old model: forgotten (reloadDocument comes without work)
        m_fieldElements.clear();
        connectSession();
        scheduleUpdate();
    }

    void onModelChanged(const PDFContentChange& change)
    {
        Q_UNUSED(change);
        scheduleUpdate();
    }

    void scheduleUpdate()
    {
        // From the event loop, once per turn (a change comes inside of the command of a field of this card)
        if (!m_isUpdateQueued && !PDFDeferredDeletion::isRetired(this))
        {
            m_isUpdateQueued = true;
            QMetaObject::invokeMethod(this, &PDFAppEditContentTagCard::onQueuedUpdate, Qt::QueuedConnection);
        }
    }

    void onQueuedUpdate()
    {
        if (m_isUpdateQueued && !PDFDeferredDeletion::isRetired(this))
        {
            updateCard();
        }
    }

    void onStructureSelectionChanged()
    {
        // Before the card shows other elements, a typed text goes to the elements it was typed for - from the event loop
        // (the signal may come inside of modelChanged of the session), and only when the model still has them
        const PDFContentStructureModelPointer model = Helper::getModel(getContext());
        const std::vector<PDFContentStructureElementId> elements = Helper::getElements(getContext(), model.get());
        if (elements != m_fieldElements)
        {
            commitFields(true);
        }
        scheduleUpdate();
    }

    void onEditingAboutToStop()
    {
        // Preview or a run follows: a typed text is given now (the editing is still allowed)
        commitFields(false);
    }

    /// The value of the language field: the value of a row of the list, or the text as typed
    QString getLanguageValue() const
    {
        const QString text = m_language->lineEdit()->text().trimmed();
        const int index = m_language->findText(text);
        return index >= 0 ? m_language->itemData(index).toString() : text;
    }

    /// Shows /Lang: the row of the list of the value, else the value itself
    void setLanguageValue(const QString& value)
    {
        const QSignalBlocker blocker(m_language);
        const int index = value.isEmpty() ? -1 : m_language->findData(value);
        m_language->setCurrentIndex(index);
        m_language->lineEdit()->setText(index >= 0 ? m_language->itemText(index) : value);
    }

    /// The text of a field, which would be written (the language: its value)
    QString getFieldText(Field field) const
    {
        return field == Field::Language ? getLanguageValue() : m_fields[size_t(field)].edit->text();
    }

    static void setProperty(PDFContentStructureProperties* properties, Field field, const QString& text)
    {
        switch (field)
        {
            case Field::AlternateText:
                properties->alternateText = text;
                break;
            case Field::ActualText:
                properties->actualText = text;
                break;
            case Field::Title:
                properties->title = text;
                break;
            case Field::Language:
                properties->language = text;
                break;
            case Field::Count:
                break;
        }
    }

    /// The fields typed and not confirmed, for the elements they were filled for: ONE SetTagProperties (now or from the
    /// event loop); an element the model has no more gets nothing. The last call of its callers.
    void commitFields(bool isQueued)
    {
        PDFContentStructureProperties properties;
        for (size_t i = 0; i < size_t(Field::Count); ++i)
        {
            TextField& field = m_fields[i];
            if (field.edit->isModified() && getFieldText(Field(i)) != field.shown)
            {
                setProperty(&properties, Field(i), getFieldText(Field(i)));
                field.shown = getFieldText(Field(i));
            }
            field.edit->setModified(false);
        }
        execute(properties, isQueued);
    }

    /// Restores the field to the value it was filled with
    void restoreField(TextField& field)
    {
        if (field.edit == m_language->lineEdit())
        {
            setLanguageValue(field.shown);
        }
        else
        {
            field.edit->setText(field.shown);
        }
        field.edit->setModified(false);
    }

    /// One SetTagProperties of the elements of the fields; nothing for empty properties or elements the model has not
    void execute(const PDFContentStructureProperties& properties, bool isQueued)
    {
        PDFAppEditContentContext* context = getContext();
        const PDFContentStructureModelPointer model = Helper::getModel(context);
        // A queued command is checked by the context when it runs: the commit of a change of the structure selection comes
        // inside of a change of the session (an element removed), where the editing is not allowed yet - the text typed
        // for the elements, which are left, is given all the same
        if (properties.isEmpty() || !context || !model || (!isQueued && !context->isEditingAllowed()) || PDFDeferredDeletion::isRetired(this))
        {
            return;
        }

        std::vector<PDFContentStructureElementId> elements;
        for (const PDFContentStructureElementId id : m_fieldElements)
        {
            const PDFContentStructureElement* element = model->getElement(id);
            if (element && !element->isRemoved && id > 0)
            {
                elements.push_back(id);
            }
        }
        if (elements.empty())
        {
            return;
        }

        PDFContentCommandPointer command = PDFContentStructureCommands::createSetTagProperties(std::move(elements), properties);
        if (isQueued)
        {
            context->requestExecute(command);
            return;
        }

        // A refused command changes nothing: the card shows the model again from the event loop
        const QPointer<PDFAppEditContentTagCard> guard(this);
        if (!context->execute(command) && guard)
        {
            scheduleUpdate();
        }
    }

    void commitField(Field field)
    {
        // Enter or the loss of the focus (queued: editingFinished comes also from a focus change while the stack is
        // rebuilt); the same text as before is no command
        TextField& fieldData = m_fields[size_t(field)];
        if (!fieldData.edit->isModified() && getFieldText(field) == fieldData.shown)
        {
            return;
        }
        PDFContentStructureProperties properties;
        if (getFieldText(field) != fieldData.shown)
        {
            setProperty(&properties, field, getFieldText(field));
            fieldData.shown = getFieldText(field);
        }
        fieldData.edit->setModified(false);
        execute(properties, true);
    }

    void onAlternateTextFinished() { commitField(Field::AlternateText); }
    void onActualTextFinished() { commitField(Field::ActualText); }
    void onTitleFinished() { commitField(Field::Title); }
    void onLanguageFinished() { commitField(Field::Language); }

    void onLanguageActivated(int index)
    {
        // A row of the list: its value is written at once
        if (index < 0)
        {
            return;
        }
        TextField& fieldData = m_fields[size_t(Field::Language)];
        const QString value = m_language->itemData(index).toString();
        if (value == fieldData.shown)
        {
            return;
        }
        fieldData.shown = value;
        fieldData.edit->setModified(false);
        PDFContentStructureProperties properties;
        properties.language = value;
        execute(properties, false);
    }

    void fillTypeCombo(const PDFContentStructureElement& element, bool isMixed)
    {
        const QSignalBlocker blocker(m_type);
        m_type->setMixed(false);
        m_type->clear();
        for (const PDFContentStructureTypeInfo& info : PDFContentStructureTypes::getOfferedTypes())
        {
            m_type->addItem(QString::fromLatin1(info.name), QString::fromLatin1(info.name));
        }
        int index = m_type->findData(QString::fromLatin1(element.type));
        if (index < 0)
        {
            // A dropped type of PDF 1.7 or a type of the document: shown with the standard type its role map leads to
            m_type->addItem(Helper::getTypeText(element), QString::fromLatin1(element.type));
            index = m_type->count() - 1;
        }
        m_type->setCurrentIndex(isMixed ? -1 : index);
        m_type->setMixed(isMixed);
    }

    void onTypeActivated(int index)
    {
        if (index < 0)
        {
            return;
        }
        PDFContentStructureProperties properties;
        properties.type = m_type->itemData(index).toString().toLatin1();

        // The same type as all the elements have: no command
        const PDFContentStructureModelPointer model = Helper::getModel(getContext());
        bool isSame = model != nullptr;
        for (const PDFContentStructureElementId id : m_fieldElements)
        {
            const PDFContentStructureElement* element = model ? model->getElement(id) : nullptr;
            isSame = isSame && element && element->type == *properties.type;
        }
        if (!isSame)
        {
            execute(properties, false);
        }
    }

    // ---- the group Table ----

    void updateTable(const PDFContentStructureModel& model, const std::vector<PDFContentStructureElementId>& elements, bool isEditing)
    {
        // Shown, when every selected element is a cell; Scope only for header cells; Headers only for the cells of one
        // table
        bool isCell = true;
        bool isHeaderCell = true;
        std::set<PDFContentStructureElementId> tables;
        PDFAppEditContentMixedValue<int> scope;
        PDFAppEditContentMixedValue<PDFInteger> rowSpan;
        PDFAppEditContentMixedValue<PDFInteger> columnSpan;
        std::vector<PDFContentTableAttributes> attributes;
        for (const PDFContentStructureElementId id : elements)
        {
            attributes.push_back(model.getTableAttributes(id));
            const PDFContentTableAttributes& value = attributes.back();
            isCell = isCell && value.isCell;
            isHeaderCell = isHeaderCell && value.isHeaderCell;
            tables.insert(value.table);
            scope.add(int(value.scope));
            rowSpan.add(value.rowSpan);
            columnSpan.add(value.columnSpan);
        }

        m_tableSection->setVisible(isCell);
        if (!isCell)
        {
            return;
        }

        m_scopeRow->setVisible(isHeaderCell);
        {
            const QSignalBlocker blocker(m_scope);
            m_scope->setMixed(false);
            m_scope->setCurrentIndex(scope.isMixed() ? -1 : m_scope->findData(scope.getValue().value_or(0)));
            m_scope->setMixed(scope.isMixed());
        }
        for (const auto& [spin, value] : { std::pair<PDFSpinBox*, const PDFAppEditContentMixedValue<PDFInteger>*>(m_rowSpan, &rowSpan), std::pair<PDFSpinBox*, const PDFAppEditContentMixedValue<PDFInteger>*>(m_columnSpan, &columnSpan) })
        {
            if (!spin->hasFocus())
            {
                spin->setValue(int(std::clamp<PDFInteger>(value->getValue().value_or(1), 1, PDFContentStructureModel::MAXIMUM_SPAN)));
                spin->setMixed(value->isMixed());
            }
            spin->setEnabled(isEditing);
        }
        m_scope->setEnabled(isEditing);

        const bool isOneTable = tables.size() == 1 && *tables.begin() >= 0;
        m_headersLabel->setVisible(isOneTable);
        m_headers->setVisible(isOneTable);
        m_headersNote->setVisible(false);
        if (isOneTable)
        {
            updateHeaders(model, *tables.begin(), attributes, isEditing);
        }
    }

    /// The choice Headers: a check box per header cell of the table (bounded) and per missing header of the selected
    /// cells; checked = every selected cell has it, partly checked = some have it
    void updateHeaders(const PDFContentStructureModel& model, PDFContentStructureElementId table, const std::vector<PDFContentTableAttributes>& attributes, bool isEditing)
    {
        std::vector<HeaderRow> rows;
        const std::vector<PDFContentStructureElementId> cells = model.getTableHeaderCells(table);
        PDFAppEditContentContext* context = getContext();
        const PDFContentTaggedPagePointer content = context ? PDFAppEditContentStructureService::getPageContentOf(context) : nullptr;
        const PDFContentContainerPointer container = context ? context->getContainer() : nullptr;
        const PDFContentTaggedPage* pageContent = (content && container && content->container == container->getKey()) ? content.get() : nullptr;
        const PDFDocument* document = context && context->getSession() ? context->getSession()->getDocument() : nullptr;

        // The texts are kept per content of the page (its container and the version of its tree) and model - a new
        // content or model makes them again; the items of the header cells are found by ONE map of the elements, made at
        // the first text, which is not kept
        const HeaderTextsKey textsKey{ pageContent != nullptr, pageContent ? pageContent->container : PDFContentContainerKey(),
                                       pageContent ? pageContent->containerVersion : 0, model.getVersion() };
        if (!(textsKey == m_headerTextsKey))
        {
            m_headerTexts.clear();
            m_headerTextsKey = textsKey;
        }
        std::optional<std::unordered_map<PDFContentStructureElementId, const PDFContentTaggedItem*>> items;
        std::map<PDFContentNodeId, int> objectUses;

        bool isSelectedHeaderLeftOut = false;
        for (size_t i = 0; i < cells.size() && rows.size() < size_t(PDFAppEditContentTagCards::MAXIMUM_HEADER_ROWS); ++i)
        {
            const PDFContentStructureElement* element = model.getElement(cells[i]);
            if (!element || std::find(m_fieldElements.cbegin(), m_fieldElements.cend(), cells[i]) != m_fieldElements.cend())
            {
                // A header cell is not its own header
                isSelectedHeaderLeftOut = isSelectedHeaderLeftOut || element != nullptr;
                continue;
            }
            HeaderRow row;
            row.header.element = cells[i];
            row.header.identifier = element->elementId.value_or(QByteArray());
            auto itText = m_headerTexts.find(cells[i]);
            if (itText == m_headerTexts.end())
            {
                if (!items)
                {
                    // The items of the header cells of the table and the header items of each of their objects
                    items = pageContent ? Helper::getHeaderItems(*pageContent, cells, &objectUses) : std::unordered_map<PDFContentStructureElementId, const PDFContentTaggedItem*>();
                }
                auto itItem = items->find(cells[i]);
                const PDFContentTaggedItem* item = itItem != items->cend() ? itItem->second : nullptr;
                itText = m_headerTexts.emplace(cells[i], Helper::getHeaderText(*element, i, item, objectUses, container.get(), document)).first;
            }
            row.text = itText->second;
            rows.push_back(std::move(row));
        }

        // The headers of /Headers, which name no element (kept, shown as missing; unchecking removes them)
        for (const PDFContentTableAttributes& value : attributes)
        {
            for (const PDFContentTableHeader& header : value.headers)
            {
                bool isKnown = false;
                for (const HeaderRow& row : rows)
                {
                    isKnown = isKnown || Helper::isSameHeader(row.header, header);
                }
                if (!isKnown && header.element < 0 && rows.size() < size_t(PDFAppEditContentTagCards::MAXIMUM_HEADER_ROWS))
                {
                    HeaderRow row;
                    row.header = header;
                    row.text = tr("Missing header (%1)").arg(QString::fromLatin1(header.identifier));
                    rows.push_back(std::move(row));
                }
            }
        }

        // How many of the selected cells have each header
        for (HeaderRow& row : rows)
        {
            size_t count = 0;
            for (const PDFContentTableAttributes& value : attributes)
            {
                count += Helper::hasHeader(value.headers, row.header) ? 1 : 0;
            }
            row.state = count == 0 ? Qt::Unchecked : (count == attributes.size() ? Qt::Checked : Qt::PartiallyChecked);
        }

        // The check boxes are made again only for other rows (a rebuilt row is retired, never deleted)
        bool isSameRows = rows.size() == m_headerRows.size();
        for (size_t i = 0; isSameRows && i < rows.size(); ++i)
        {
            isSameRows = rows[i].header == m_headerRows[i].header && rows[i].text == m_headerRows[i].text && m_headerRows[i].box;
        }
        if (!isSameRows)
        {
            for (HeaderRow& row : m_headerRows)
            {
                if (row.box)
                {
                    m_headersLayout->removeWidget(row.box);
                    PDFDeferredDeletion::retire(row.box.data());
                }
            }
            int index = 0;
            for (HeaderRow& row : rows)
            {
                row.box = new QCheckBox(row.text, m_headers);
                // The object name is shared by the rows (the tests find them as a group); the accessible identifier,
                // which replaces the whole AutomationId path, makes each row unique in the window (one card Tag exists)
                row.box->setObjectName(QStringLiteral("editContentTagHeader"));
                row.box->setAccessibleIdentifier(QStringLiteral("editContentTagHeader-%1").arg(index++));
                m_headersLayout->addWidget(row.box);
                connect(row.box.data(), &QCheckBox::clicked, this, &PDFAppEditContentTagCard::onHeaderClicked);
            }
        }
        else
        {
            for (size_t i = 0; i < rows.size(); ++i)
            {
                rows[i].box = m_headerRows[i].box;
            }
        }
        m_headerRows = std::move(rows);

        for (HeaderRow& row : m_headerRows)
        {
            const QSignalBlocker blocker(row.box.data());
            row.box->setTristate(row.state == Qt::PartiallyChecked);
            row.box->setCheckState(row.state);
            row.box->setEnabled(isEditing);
        }

        // "no header cell" is false, when the only header cells of the table are the selected cells themselves
        m_headersNote->setText(isSelectedHeaderLeftOut ? tr("The table has no other header cell.") : tr("The table has no header cell."));
        m_headersNote->setVisible(m_headerRows.empty());
    }

    void onHeaderClicked()
    {
        // The decision of the coordinator (R26-4): ONLY the clicked header changes, in every selected cell - added, when
        // the row was unchecked or partly checked, removed, when it was checked; every other header of every cell stays
        // (also one, which has no row). The cells with the same new list share one SetTagProperties; more lists are one
        // step of undo (a macro).
        const QObject* source = sender();
        const HeaderRow* clicked = nullptr;
        for (const HeaderRow& row : m_headerRows)
        {
            clicked = (!clicked && row.box == source) ? &row : clicked;
        }
        PDFAppEditContentContext* context = getContext();
        const PDFContentStructureModelPointer model = Helper::getModel(context);
        if (!clicked || !context || !model || !context->isEditingAllowed() || PDFDeferredDeletion::isRetired(this))
        {
            return;
        }

        const PDFContentTableHeader header = clicked->header;
        const bool isAdded = clicked->state != Qt::Checked;
        HeaderGroups groups;
        for (const PDFContentStructureElementId id : m_fieldElements)
        {
            const PDFContentStructureElement* element = model->getElement(id);
            if (!element || element->isRemoved)
            {
                continue;
            }
            const std::vector<PDFContentTableHeader> oldHeaders = model->getTableAttributes(id).headers;
            if (Helper::hasHeader(oldHeaders, header) == isAdded)
            {
                // The cell has it already / has it not: nothing changes
                continue;
            }
            std::vector<PDFContentTableHeader> headers;
            for (const PDFContentTableHeader& item : oldHeaders)
            {
                if (!Helper::isSameHeader(header, item))
                {
                    headers.push_back(item);
                }
            }
            if (isAdded)
            {
                headers = oldHeaders;
                headers.push_back(header);
            }

            // The group of the same list (the cells of one selection, bounded by the selection)
            bool isGrouped = false;
            for (auto& group : groups)
            {
                if (!isGrouped && group.first == headers)
                {
                    group.second.push_back(id);
                    isGrouped = true;
                }
            }
            if (!isGrouped)
            {
                groups.emplace_back(std::move(headers), std::vector<PDFContentStructureElementId>{ id });
            }
        }
        executeHeaderGroups(groups);
    }

    /// The new /Headers and the cells, which get them
    using HeaderGroups = std::vector<std::pair<std::vector<PDFContentTableHeader>, std::vector<PDFContentStructureElementId>>>;

    /// One SetTagProperties of /Headers per group of the cells, all of them one step of undo; a refusal shows the
    /// model again from the event loop
    void executeHeaderGroups(const HeaderGroups& groups)
    {
        PDFAppEditContentContext* context = getContext();
        if (groups.empty() || !context)
        {
            scheduleUpdate();
            return;
        }

        const QPointer<PDFAppEditContentTagCard> guard(this);
        const QPointer<PDFAppEditContentContext> contextGuard(context);
        const bool isMacro = groups.size() > 1;
        if (isMacro)
        {
            context->beginMacro(tr("Headers"));
        }
        bool isRefused = false;
        for (const auto& [headers, cells] : groups)
        {
            if (!contextGuard || PDFDeferredDeletion::isRetired(contextGuard.data()))
            {
                break;
            }
            PDFContentStructureProperties properties;
            properties.headers = headers;
            isRefused = !contextGuard->execute(PDFContentStructureCommands::createSetTagProperties(cells, properties)) || isRefused;
        }
        if (isMacro && contextGuard)
        {
            contextGuard->endMacro();
        }
        if (isRefused && guard && !PDFDeferredDeletion::isRetired(this))
        {
            scheduleUpdate();
        }
    }

    void onScopeActivated(int index)
    {
        if (index >= 0)
        {
            PDFContentStructureProperties properties;
            properties.scope = PDFContentTableAttributes::Scope(m_scope->itemData(index).toInt());
            execute(properties, false);
        }
    }

    void onRowSpanEntered(int value)
    {
        PDFContentStructureProperties properties;
        properties.rowSpan = PDFInteger(value);
        execute(properties, false);
    }

    void onColumnSpanEntered(int value)
    {
        PDFContentStructureProperties properties;
        properties.columnSpan = PDFInteger(value);
        execute(properties, false);
    }

    // ---- Content of the tag ----

    void updateContent(const PDFAppEditContentContext* context, const PDFContentStructureModel& model, const std::vector<PDFContentStructureElementId>& elements)
    {
        // On this page: the objects of the elements on the shown page (without the descendants - they have their own rows
        // in the tree); Child tags: the child elements; a line, when an element has content items of another page (the
        // children of the model, no page is loaded for it)
        const PDFContentTaggedPagePointer content = PDFAppEditContentStructureService::getPageContentOf(context);
        const bool isContentKnown = content && content->container == context->getContainerKey();
        const PDFObjectReference page = context->getPageKey().reference;
        std::vector<PDFContentNodeId> objects;
        PDFInteger childTags = 0;
        bool hasOtherPages = false;
        for (const PDFContentStructureElementId id : elements)
        {
            const PDFContentStructureElement* element = model.getElement(id);
            for (const PDFContentStructureChild& child : element->children)
            {
                switch (child.kind)
                {
                    case PDFContentStructureChild::Kind::Element:
                    {
                        const PDFContentStructureElement* childElement = model.getElement(child.element);
                        childTags += (childElement && !childElement->isRemoved) ? 1 : 0;
                        break;
                    }
                    case PDFContentStructureChild::Kind::MarkedContent:
                    case PDFContentStructureChild::Kind::MarkedContentReference:
                    case PDFContentStructureChild::Kind::ObjectReference:
                    {
                        const PDFObjectReference childPage = child.page.isValid() ? child.page : element->page;
                        hasOtherPages = hasOtherPages || (childPage.isValid() && childPage != page);
                        break;
                    }
                }
            }
            if (const PDFContentTaggedItem* item = isContentKnown ? content->getItem(id) : nullptr)
            {
                objects.insert(objects.end(), item->objects.cbegin(), item->objects.cend());
            }
        }

        m_onPage->setText(isContentKnown ? Helper::getObjectsText(PDFInteger(objects.size())) : QStringLiteral("…"));
        m_childTags->setText(PDFAppLocale::formatNumber(childTags));
        m_otherPages->setVisible(hasOtherPages);

        // The rows of the objects (read only; the first MAXIMUM_CONTENT_ROWS, then "... and N more"), made again only
        // for another list
        if (objects == m_rowObjects && content == m_rowsContent.lock())
        {
            return;
        }
        m_rowObjects = objects;
        m_rowsContent = content;
        for (const QPointer<QWidget>& row : m_rowWidgets)
        {
            if (row)
            {
                m_rowsLayout->removeWidget(row);
                PDFDeferredDeletion::retire(row.data());
            }
        }
        m_rowWidgets.clear();

        const PDFContentEditSession* session = context->getSession();
        const PDFContentContainerPointer container = context->getContainer();
        const size_t shown = std::min(objects.size(), size_t(PDFAppEditContentTagCards::MAXIMUM_CONTENT_ROWS));
        for (size_t i = 0; i < shown && container; ++i)
        {
            const PDFContentNodePointer node = container->getNode(objects[i]);
            if (node)
            {
                PDFLabel* row = PDFAppEditContentCardTools::createLabel(Helper::getObjectRowText(*node, session->getDocument()), PDFThemeFonts::Role::Small, PDFThemeColors::TextSecondary, m_rows);
                row->setObjectName(QStringLiteral("editContentTagObjectRow"));
                row->setWordWrap(false);
                m_rowsLayout->addWidget(row);
                m_rowWidgets.emplace_back(row);
            }
        }
        if (objects.size() > shown)
        {
            PDFLabel* more = PDFAppEditContentCardTools::createNote(tr("… and %Ln more", nullptr, Helper::getCount(objects.size() - shown)), m_rows);
            more->setObjectName(QStringLiteral("editContentTagObjectMore"));
            m_rowsLayout->addWidget(more);
            m_rowWidgets.emplace_back(more);
        }
    }

    void onSelectOnPageClicked()
    {
        if (PDFAppEditContentContext* context = getContext())
        {
            context->triggerAction(QString::fromLatin1(PDFAppEditContentActionIds::TAG_SELECT_ON_PAGE));
        }
    }

    void onRemoveClicked()
    {
        if (PDFAppEditContentContext* context = getContext())
        {
            context->triggerAction(QString::fromLatin1(PDFAppEditContentActionIds::TAG_REMOVE));
        }
    }

    /// A row of the choice Headers
    struct HeaderRow
    {
        PDFContentTableHeader header;
        QString text;
        Qt::CheckState state = Qt::Unchecked;
        QPointer<QCheckBox> box;
    };

    PDFExpanderCard* m_tagSection = nullptr;
    PDFExpanderCard* m_tableSection = nullptr;
    PDFExpanderCard* m_contentSection = nullptr;
    PDFExpanderCard* m_actionSection = nullptr;
    PDFComboBox* m_type = nullptr;
    PDFComboBox* m_language = nullptr;
    TextField m_fields[size_t(Field::Count)];
    PDFComboBox* m_scope = nullptr;
    QWidget* m_scopeRow = nullptr;
    PDFLabel* m_headersLabel = nullptr;
    QWidget* m_headers = nullptr;
    QVBoxLayout* m_headersLayout = nullptr;
    PDFLabel* m_headersNote = nullptr;
    /// What the texts of the header cells were made for
    struct HeaderTextsKey
    {
        bool hasContent = false;                ///< The content of the shown page was known
        PDFContentContainerKey container;       ///< Its container ...
        quint64 containerVersion = 0;           ///< ... and the version of its tree
        quint64 model = 0;                      ///< The version of the model

        bool operator==(const HeaderTextsKey&) const = default;
    };

    std::vector<HeaderRow> m_headerRows;
    std::map<PDFContentStructureElementId, QString> m_headerTexts;      ///< The texts of the header cells made for m_headerTextsKey
    HeaderTextsKey m_headerTextsKey;
    PDFSpinBox* m_rowSpan = nullptr;
    PDFSpinBox* m_columnSpan = nullptr;
    PDFLabel* m_onPage = nullptr;
    PDFLabel* m_childTags = nullptr;
    PDFLabel* m_otherPages = nullptr;
    QWidget* m_rows = nullptr;
    QVBoxLayout* m_rowsLayout = nullptr;
    std::vector<QPointer<QWidget>> m_rowWidgets;
    std::vector<PDFContentNodeId> m_rowObjects;                 ///< The objects the rows show
    std::weak_ptr<const PDFContentTaggedPage> m_rowsContent;    ///< The content they were read from
    QPushButton* m_selectOnPage = nullptr;
    QPushButton* m_remove = nullptr;
    std::vector<PDFContentStructureElementId> m_fieldElements;  ///< The elements the fields were filled for
    PDFContentStructureModelPointer m_model;                    ///< The model the card shows
    bool m_isUpdateQueued = false;
};

// ---------------------------------------------------------------------------------------------------------------------
//  The card Artifact (its own Selection, Artifact, Actions; frame -structure-artifact)
// ---------------------------------------------------------------------------------------------------------------------

class PDFAppEditContentArtifactCard : public PDFAppEditContentCard
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentArtifactCard)

public:
    using Helper = PDFAppEditContentTagCardsHelper;

    /// The most artifacts named in the head
    static constexpr size_t MAXIMUM_NAMES = 8;

    explicit PDFAppEditContentArtifactCard(PDFAppEditContentContext* context, QWidget* parent) :
        PDFAppEditContentCard(context, QLatin1String(PDFAppEditContentCardIds::ARTIFACT), parent)
    {
        // The head in the form of the card Selection with the tag "Artifact"
        PDFExpanderCard* head = addSection(tr("Selection"), QStringLiteral("head"));
        head->setBadgeText(tr("Artifact"));
        QVBoxLayout* headLayout = nullptr;
        QWidget* headContent = PDFAppEditContentCardTools::createColumn(head, &headLayout);
        m_title = PDFAppEditContentCardTools::createLabel(QString(), PDFThemeFonts::Role::BodySemiBold, PDFThemeColors::TextPrimary, headContent);
        m_title->setObjectName(QStringLiteral("editContentArtifactTitle"));
        m_names = PDFAppEditContentCardTools::createNote(QString(), headContent);
        m_names->setObjectName(QStringLiteral("editContentArtifactNames"));
        headLayout->addWidget(m_title);
        headLayout->addWidget(m_names);
        head->setContentWidget(headContent);

        // Artifact: Type, Subtype (Pagination only), the note of the frame
        PDFExpanderCard* artifact = addSection(tr("Artifact"), QStringLiteral("artifact"));
        QVBoxLayout* layout = nullptr;
        QWidget* content = PDFAppEditContentCardTools::createColumn(artifact, &layout);
        m_type = new PDFComboBox(content);
        m_type->setObjectName(QStringLiteral("editContentArtifactType"));
        m_type->setAccessibleName(tr("Type"));
        m_type->setCompact(true);
        m_subtype = new PDFComboBox(content);
        m_subtype->setObjectName(QStringLiteral("editContentArtifactSubtype"));
        m_subtype->setAccessibleName(tr("Subtype"));
        m_subtype->setCompact(true);
        layout->addWidget(PDFAppEditContentCardTools::createFieldRow(tr("Type"), m_type, content, Helper::COMBO_WIDTH));
        layout->addWidget(PDFAppEditContentCardTools::createFieldRow(tr("Subtype"), m_subtype, content, Helper::COMBO_WIDTH));
        layout->addWidget(PDFAppEditContentCardTools::createLabel(tr("Page numbers, running headers and decoration are artifacts. New content from Add Page Numbers is marked this way automatically."),
                                                                  PDFThemeFonts::Role::CaptionRegular, PDFThemeColors::TextMuted, content));
        artifact->setContentWidget(content);

        // Actions: Tag as..., Select on Page on its own line
        PDFExpanderCard* actionSection = addSection(tr("Actions"), QStringLiteral("actions"));
        QVBoxLayout* actionLayout = nullptr;
        QWidget* actions = PDFAppEditContentCardTools::createColumn(actionSection, &actionLayout);
        m_tagAs = new QPushButton(tr("Tag as…"), actions);
        m_tagAs->setObjectName(QStringLiteral("editContentArtifactTagAs"));
        m_tagAs->setIcon(PDFThemeIcons::getIcon(QStringLiteral("structure-tag")));
        m_selectOnPage = new QPushButton(tr("Select on Page"), actions);
        m_selectOnPage->setObjectName(QStringLiteral("editContentArtifactSelectOnPage"));
        m_selectOnPage->setIcon(PDFThemeIcons::getIcon(QStringLiteral("select-all")));
        actionLayout->addWidget(m_tagAs, 0, Qt::AlignLeft);
        actionLayout->addWidget(m_selectOnPage, 0, Qt::AlignLeft);
        actionSection->setContentWidget(actions);

        connect(m_type, &PDFComboBox::activated, this, &PDFAppEditContentArtifactCard::onTypeActivated);
        connect(m_subtype, &PDFComboBox::activated, this, &PDFAppEditContentArtifactCard::onSubtypeActivated);
        connect(m_tagAs, &QPushButton::clicked, this, &PDFAppEditContentArtifactCard::onTagAsClicked);
        connect(m_selectOnPage, &QPushButton::clicked, this, &PDFAppEditContentArtifactCard::onSelectOnPageClicked);
        if (context)
        {
            if (PDFAppEditContentStructureService* structure = qobject_cast<PDFAppEditContentStructureService*>(context->getService(QString::fromLatin1(PDFAppEditContentServiceIds::STRUCTURE))))
            {
                PDFDeferredDeletion::connect(structure, &PDFAppEditContentStructureService::pageContentChanged, this, &PDFAppEditContentArtifactCard::onContentChanged);
            }
        }
    }

    virtual void updateCard() override
    {
        PDFAppEditContentContext* context = getContext();
        const PDFContentTaggedPagePointer content = context ? PDFAppEditContentStructureService::getPageContentOf(context) : nullptr;
        if (!content || content->container != context->getContainerKey())
        {
            m_title->setText(tr("Artifacts"));
            m_names->setText(QStringLiteral("…"));
            m_type->setEnabled(false);
            m_subtype->setEnabled(false);
            m_tagAs->setEnabled(false);
            m_selectOnPage->setEnabled(false);
            return;
        }

        // The head: "Artifacts · 4 objects" and the names of the artifacts (their subtype, type or the kind of their
        // first object) as one sentence-case list (frame -structure-artifact: "Header text, page number, highlight
        // band, footer band"): lower case after the first name, a repeated name once with its count ("path ×2")
        const size_t objectCount = content->getArtifactObjects().size();
        m_title->setText(tr("Artifacts · %1").arg(Helper::getObjectsText(PDFInteger(objectCount))));
        std::vector<std::pair<QString, PDFInteger>> names;
        bool isNameCut = false;
        const PDFContentContainerPointer container = context->getContainer();
        PDFAppEditContentMixedValue<QByteArray> type;
        PDFAppEditContentMixedValue<QByteArray> subtype;
        for (const PDFContentTaggedArtifact& artifact : content->artifacts)
        {
            type.add(artifact.type);
            subtype.add(artifact.subtype);

            QString name;
            if (!artifact.subtype.isEmpty())
            {
                name = PDFContentStructureTypes::getArtifactText(artifact.subtype);
            }
            else if (!artifact.type.isEmpty())
            {
                name = PDFContentStructureTypes::getArtifactText(artifact.type);
            }
            else if (const PDFContentNodePointer node = (container && !artifact.objects.empty()) ? container->getNode(artifact.objects.front()) : nullptr)
            {
                name = PDFAppEditContentObjectsModel::getKindText(*node, context->getSession()->getDocument());
            }
            if (name.isEmpty())
            {
                continue;
            }

            // The distinct names in the order they first come (at most MAXIMUM_NAMES), each with its count
            bool isCounted = false;
            for (std::pair<QString, PDFInteger>& entry : names)
            {
                if (!isCounted && entry.first == name)
                {
                    ++entry.second;
                    isCounted = true;
                }
            }
            if (!isCounted && names.size() < MAXIMUM_NAMES)
            {
                names.emplace_back(name, 1);
            }
            else if (!isCounted)
            {
                isNameCut = true;
            }
        }
        m_names->setText(Helper::getNameList(names, isNameCut));
        m_names->setVisible(!names.empty());

        // Type: None and the types of Table 363 (and a type of the document); Subtype: None and the subtypes of
        // Pagination (and a subtype of the document)
        m_isTypeMixed = type.isMixed();
        m_isSubtypeMixed = subtype.isMixed();
        m_typeValue = type.getValue().value_or(QByteArray());
        m_subtypeValue = subtype.getValue().value_or(QByteArray());
        fillCombo(m_type, PDFContentStructureTypes::getArtifactTypes(), m_typeValue, m_isTypeMixed);
        fillCombo(m_subtype, PDFContentStructureTypes::getArtifactSubtypes(QByteArrayLiteral("Pagination")), m_subtypeValue, m_isSubtypeMixed);

        const bool hasTargets = !Helper::getArtifactNodes(context).empty();
        const bool isEditing = context->isEditingAllowed() && hasTargets && Helper::isPageEdited(context);
        m_type->setEnabled(isEditing);
        m_subtype->setEnabled(isEditing && !m_isTypeMixed && m_typeValue == "Pagination");
        m_tagAs->setEnabled(isEditing);
        m_selectOnPage->setEnabled(hasTargets);
    }

private:
    static void fillCombo(PDFComboBox* combo, const std::vector<QByteArray>& names, const QByteArray& value, bool isMixed)
    {
        const QSignalBlocker blocker(combo);
        combo->setMixed(false);
        combo->clear();
        combo->addItem(PDFContentStructureTypes::getArtifactText(QByteArray()), QString());
        for (const QByteArray& name : names)
        {
            combo->addItem(PDFContentStructureTypes::getArtifactText(name), QString::fromLatin1(name));
        }
        int index = combo->findData(QString::fromLatin1(value));
        if (index < 0)
        {
            // A type or a subtype of the document: shown by its name and kept
            combo->addItem(QString::fromLatin1(value), QString::fromLatin1(value));
            index = combo->count() - 1;
        }
        combo->setCurrentIndex(isMixed ? -1 : index);
        combo->setMixed(isMixed);
    }

    /// ONE MarkArtifact of the objects of all the artifacts of the page with the type and the subtype; a refusal shows
    /// the artifacts again from the event loop
    void markArtifacts(const QByteArray& type, const QByteArray& subtype)
    {
        PDFAppEditContentContext* context = getContext();
        std::vector<PDFContentNodeReference> nodes = Helper::getArtifactNodes(context);
        if (!context || nodes.empty())
        {
            return;
        }
        const QPointer<PDFAppEditContentArtifactCard> guard(this);
        if (!context->execute(PDFContentStructureCommands::createMarkArtifact(std::move(nodes), type, subtype)) && guard && !PDFDeferredDeletion::isRetired(this))
        {
            onContentChanged();
        }
    }

    void onTypeActivated(int index)
    {
        if (index < 0)
        {
            return;
        }
        // Another type than Pagination has no subtype; a mixed subtype becomes None (contract 9)
        const QByteArray type = m_type->itemData(index).toString().toLatin1();
        const QByteArray subtype = (type == "Pagination" && !m_isSubtypeMixed) ? m_subtypeValue : QByteArray();
        if (!m_isTypeMixed && !m_isSubtypeMixed && type == m_typeValue && subtype == m_subtypeValue)
        {
            return;
        }
        markArtifacts(type, subtype);
    }

    void onSubtypeActivated(int index)
    {
        if (index < 0)
        {
            return;
        }
        const QByteArray subtype = m_subtype->itemData(index).toString().toLatin1();
        if (!m_isSubtypeMixed && subtype == m_subtypeValue)
        {
            return;
        }
        markArtifacts(QByteArrayLiteral("Pagination"), subtype);
    }

    void onTagAsClicked()
    {
        // The menu of the types for the objects of the artifacts, below the button (frame -structure-tag-selection)
        if (PDFAppEditContentTagService* service = PDFAppEditContentTagService::find(getContext()))
        {
            service->openTagAsMenu(m_tagAs);
        }
    }

    void onSelectOnPageClicked()
    {
        if (PDFAppEditContentContext* context = getContext())
        {
            context->triggerAction(QString::fromLatin1(PDFAppEditContentActionIds::ARTIFACT_SELECT_ON_PAGE));
        }
    }

    void onContentChanged()
    {
        if (!m_isUpdateQueued && !PDFDeferredDeletion::isRetired(this))
        {
            m_isUpdateQueued = true;
            QMetaObject::invokeMethod(this, &PDFAppEditContentArtifactCard::onQueuedUpdate, Qt::QueuedConnection);
        }
    }

    void onQueuedUpdate()
    {
        m_isUpdateQueued = false;
        if (!PDFDeferredDeletion::isRetired(this))
        {
            updateCard();
        }
    }

    PDFLabel* m_title = nullptr;
    PDFLabel* m_names = nullptr;
    PDFComboBox* m_type = nullptr;
    PDFComboBox* m_subtype = nullptr;
    QPushButton* m_tagAs = nullptr;
    QPushButton* m_selectOnPage = nullptr;
    QByteArray m_typeValue;
    QByteArray m_subtypeValue;
    bool m_isTypeMixed = false;
    bool m_isSubtypeMixed = false;
    bool m_isUpdateQueued = false;
};

// ---------------------------------------------------------------------------------------------------------------------
//  The card Actions of a selection of content objects (frame -structure-tag-selection)
// ---------------------------------------------------------------------------------------------------------------------

class PDFAppEditContentTagActionsCard : public PDFAppEditContentCard
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentTagActionsCard)

public:
    explicit PDFAppEditContentTagActionsCard(PDFAppEditContentContext* context, QWidget* parent) :
        PDFAppEditContentCard(context, QLatin1String(PDFAppEditContentCardIds::TAG_ACTIONS), parent)
    {
        PDFExpanderCard* section = addSection(tr("Actions"));
        QVBoxLayout* layout = nullptr;
        QWidget* actions = PDFAppEditContentCardTools::createColumn(section, &layout);
        m_tagAs = new QPushButton(tr("Tag as…"), actions);
        m_tagAs->setObjectName(QStringLiteral("editContentTagActionsTagAs"));
        m_tagAs->setIcon(PDFThemeIcons::getIcon(QStringLiteral("structure-tag")));
        m_markArtifact = new QPushButton(tr("Mark as Artifact"), actions);
        m_markArtifact->setObjectName(QStringLiteral("editContentTagActionsMarkArtifact"));
        m_markArtifact->setIcon(PDFThemeIcons::getIcon(QStringLiteral("artifact")));
        layout->addWidget(m_tagAs, 0, Qt::AlignLeft);
        layout->addWidget(m_markArtifact, 0, Qt::AlignLeft);
        section->setContentWidget(actions);

        connect(m_tagAs, &QPushButton::clicked, this, &PDFAppEditContentTagActionsCard::onTagAsClicked);
        connect(m_markArtifact, &QPushButton::clicked, this, &PDFAppEditContentTagActionsCard::onMarkArtifactClicked);
    }

    virtual void updateCard() override
    {
        // Enabled as the actions are (the editing, the changeable selection, a page)
        const PDFAppEditContentContext* context = getContext();
        const PDFAppEditContentRegistry* registry = context ? context->getRegistry() : nullptr;
        const PDFAppEditContentActionEntry* tagAs = registry ? registry->findAction(QString::fromLatin1(PDFAppEditContentActionIds::TAG_AS)) : nullptr;
        const PDFAppEditContentActionEntry* markArtifact = registry ? registry->findAction(QString::fromLatin1(PDFAppEditContentActionIds::MARK_ARTIFACT)) : nullptr;
        m_tagAs->setEnabled(tagAs && tagAs->isEnabled(context));
        m_markArtifact->setEnabled(markArtifact && markArtifact->isEnabled(context));
    }

    virtual QString getFocusStatusText(const QWidget* focused) const override
    {
        if (focused == m_tagAs)
        {
            return tr("Tag as · puts the selected objects into a new tag of a type");
        }
        if (focused == m_markArtifact)
        {
            return tr("Mark as Artifact · a screen reader skips decoration, page numbers and running headers");
        }
        return QString();
    }

private:
    void onTagAsClicked()
    {
        // The menu 4 px below the button, its leading edge at the leading edge of the button (frame
        // -structure-tag-selection; mirrored right to left)
        if (PDFAppEditContentTagService* service = PDFAppEditContentTagService::find(getContext()))
        {
            service->openTagAsMenu(m_tagAs);
        }
    }

    void onMarkArtifactClicked()
    {
        if (PDFAppEditContentContext* context = getContext())
        {
            context->triggerAction(QString::fromLatin1(PDFAppEditContentActionIds::MARK_ARTIFACT));
        }
    }

    QPushButton* m_tagAs = nullptr;
    QPushButton* m_markArtifact = nullptr;
};

// ---------------------------------------------------------------------------------------------------------------------
//  The row Tag of the card Layer and tag (a card row entry; frames edit-content-v2, -structure-tag-selection)
// ---------------------------------------------------------------------------------------------------------------------

class PDFAppEditContentTagRow : public QWidget
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentTagRow)

public:
    using Helper = PDFAppEditContentTagCardsHelper;

    /// The value of the row for an artifact and for no tag (the choices CHOICE_TYPE_PREFIX + type name are the types)
    static constexpr const char* NONE_VALUE = "none";

    explicit PDFAppEditContentTagRow(PDFAppEditContentContext* context, QWidget* parent) :
        QWidget(parent),
        m_context(context)
    {
        setObjectName(QStringLiteral("editContentTagRow"));
        QVBoxLayout* layout = new QVBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        m_combo = new PDFComboBox(this);
        m_combo->setObjectName(QStringLiteral("editContentTagRowCombo"));
        m_combo->setAccessibleName(tr("Tag"));
        m_combo->setCompact(true);
        layout->addWidget(PDFAppEditContentCardTools::createFieldRow(tr("Tag"), m_combo, this, Helper::COMBO_WIDTH));

        // R27-2: the note of the frames under the row (-text-new-box: new content, which is not tagged; -image-selected:
        // a figure without an alternate text); the gap 8 of the card above it
        layout->setSpacing(8);
        m_note = PDFAppEditContentCardTools::createNote(QString(), this);
        m_note->setObjectName(QStringLiteral("editContentTagRowNote"));
        m_note->setVisible(false);
        layout->addWidget(m_note);
        connect(m_combo, &PDFComboBox::activated, this, &PDFAppEditContentTagRow::onActivated);

        if (context)
        {
            // The context and its children live longer than the row (a part of a card)
            PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::sessionReplaced, this, &PDFAppEditContentTagRow::onSessionReplaced);
            PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::containerChanged, this, &PDFAppEditContentTagRow::onChanged);
            if (PDFAppEditContentSelection* selection = context->getSelection())
            {
                PDFDeferredDeletion::connect(selection, &PDFAppEditContentSelection::changed, this, &PDFAppEditContentTagRow::onChanged);
            }
            if (PDFAppEditContentOptions* options = context->getOptions())
            {
                // The notes depend on the current tab of the left panel
                PDFDeferredDeletion::connect(options, &PDFAppEditContentOptions::changed, this, &PDFAppEditContentTagRow::onOptionChanged);
            }

            // The row needs the model in every tab
            Helper::ensureModel(context);
        }
        connectSession();
        updateRow();
    }

private:
    void connectSession()
    {
        if (PDFContentEditSession* session = m_context ? m_context->getSession() : nullptr)
        {
            PDFDeferredDeletion::connect(session, &PDFContentEditSession::modelChanged, this, &PDFAppEditContentTagRow::onModelChanged, Qt::UniqueConnection);
            PDFDeferredDeletion::connect(session, &PDFContentEditSession::structureLoaded, this, &PDFAppEditContentTagRow::onChanged, Qt::UniqueConnection);
        }
    }

    /// The tag of the selected objects: None, the type of the short list, Artifact, the type of an element, which is
    /// not in the list (shown by getElementText); Mixed for objects, which differ
    void updateRow()
    {
        PDFAppEditContentContext* context = m_context.data();
        const PDFContentStructureModelPointer model = Helper::getModel(context);
        const PDFContentContainerPointer container = context ? context->getContainer() : nullptr;

        const QSignalBlocker blocker(m_combo);
        m_combo->setMixed(false);
        m_combo->clear();
        m_combo->addItem(tr("None"), QString::fromLatin1(NONE_VALUE));
        for (const QByteArray& type : PDFContentStructureTypes::getMenuTypes())
        {
            m_combo->addItem(PDFContentStructureTypes::getMenuText(type), QString::fromLatin1(PDFAppEditContentTagCards::CHOICE_TYPE_PREFIX) + QString::fromLatin1(type));
        }
        m_combo->addItem(tr("Artifact"), QString::fromLatin1(PDFAppEditContentTagCards::CHOICE_ARTIFACT));
        if (!context || !model || !container || !Helper::isPageEdited(context))
        {
            // The model is not read yet: the row waits (structureLoaded). A level of a form or a pattern cell: the core
            // tells no tag of its content (R27-6) - no value, not None
            m_combo->setCurrentIndex(-1);
            m_combo->setEnabled(false);
            m_shownValue.clear();
            m_note->setVisible(false);
            return;
        }

        // The tags of the inspected objects (bounded by the inspected nodes of the card tools)
        bool isTruncated = false;
        PDFAppEditContentMixedValue<QString> value;
        QString otherText;
        PDFAppEditContentMixedValue<PDFContentStructureElementId> taggedElement;
        for (const PDFAppEditContentCardTools::SelectedNode& node : PDFAppEditContentCardTools::getInspectedNodes(context, &isTruncated))
        {
            const PDFContentNodeTag tag = PDFContentTagging::getTagOfNode(container.get(), model.get(), node.reference.node);
            taggedElement.add(tag.kind == PDFContentNodeTag::Kind::Tagged ? tag.element : PDFContentStructureElementId(-1));
            switch (tag.kind)
            {
                case PDFContentNodeTag::Kind::NotTagged:
                    value.add(QString::fromLatin1(NONE_VALUE));
                    break;
                case PDFContentNodeTag::Kind::Artifact:
                    value.add(QString::fromLatin1(PDFAppEditContentTagCards::CHOICE_ARTIFACT));
                    break;
                case PDFContentNodeTag::Kind::Tagged:
                {
                    const PDFContentStructureElement* element = model->getElement(tag.element);
                    const QByteArray type = element ? element->type : QByteArray();
                    value.add(QString::fromLatin1(PDFAppEditContentTagCards::CHOICE_TYPE_PREFIX) + QString::fromLatin1(type));
                    if (element && otherText.isEmpty())
                    {
                        otherText = Helper::getTypeText(*element);
                    }
                    break;
                }
            }
        }

        // The notes of the frames (R27-2), outside of the tabs Structure (its own notice and cards say it) and Layers (the
        // note of the layers stands there): the objects are not tagged in a tagged document - the sentence of the frame
        // -text-new-box with "This content is" for its "New content is" (the session cannot tell a new object from one
        // the document had, so the note is true for both; the decision for R30-3); the objects are of one element,
        // whose standard type is Figure, without /Alt
        const PDFAppEditContentOptions* options = context->getOptions();
        const QString tab = options ? options->getValue(QString::fromLatin1(PDFAppEditContentOptions::LEFT_TAB)).toString() : QString();
        const bool isNoteTab = tab != QLatin1StringView(PDFAppEditContentTabEntry::TAB_STRUCTURE) && tab != QLatin1StringView(PDFAppEditContentTabEntry::TAB_LAYERS);
        const PDFContentStructureElement* figure = (!taggedElement.isMixed() && taggedElement.getValue()) ? model->getElement(*taggedElement.getValue()) : nullptr;
        QString note;
        if (isNoteTab && !isTruncated && !value.isMixed() && value.getValue() == QString::fromLatin1(NONE_VALUE) && !model->isEmpty())
        {
            note = tr("This content is not tagged. Tag it here or in the Structure tab; until then the Structure tab lists it under Not tagged.");
        }
        else if (isNoteTab && !isTruncated && figure && figure->standardType == "Figure" && figure->alternateText.value_or(QString()).trimmed().isEmpty())
        {
            note = tr("A figure needs an alternate text. Add it in the Structure tab.");
        }
        m_note->setText(note);
        m_note->setVisible(!note.isEmpty());

        const bool isMixed = value.isMixed() || isTruncated;
        int index = value.getValue() ? m_combo->findData(*value.getValue()) : -1;
        if (!isMixed && value.getValue() && index < 0)
        {
            // The one tag of the selection, which is not in the short list
            m_combo->addItem(otherText, *value.getValue());
            index = m_combo->count() - 1;
        }
        m_shownValue = isMixed ? QString() : value.getValue().value_or(QString());
        m_combo->setCurrentIndex(isMixed ? -1 : index);
        m_combo->setMixed(isMixed);

        const PDFAppEditContentActionEntry* tagAs = context->getRegistry() ? context->getRegistry()->findAction(QString::fromLatin1(PDFAppEditContentActionIds::TAG_AS)) : nullptr;
        m_combo->setEnabled(tagAs && tagAs->isEnabled(context));
    }

    void onActivated(int index)
    {
        // None = Untag, Artifact = Mark as Artifact, a type = TagContent into a NEW element of the type; the value the
        // objects have already does nothing. The actions run from the event loop (the last call).
        PDFAppEditContentContext* context = m_context.data();
        const QString value = index >= 0 ? m_combo->itemData(index).toString() : QString();
        if (!context || value.isEmpty() || value == m_shownValue)
        {
            return;
        }
        if (value == QLatin1StringView(NONE_VALUE))
        {
            context->triggerAction(QString::fromLatin1(PDFAppEditContentActionIds::UNTAG));
        }
        else if (value == QLatin1StringView(PDFAppEditContentTagCards::CHOICE_ARTIFACT))
        {
            context->triggerAction(QString::fromLatin1(PDFAppEditContentActionIds::MARK_ARTIFACT));
        }
        else
        {
            context->triggerAction(QString::fromLatin1(PDFAppEditContentActionIds::TAG_AS), value);
        }

        // The combo shows the tag of the objects again (a refused command leaves them as they are)
        onChanged();
    }

    void onChanged()
    {
        // From the event loop, once per turn (a change comes inside of a command)
        if (!m_isUpdateQueued && !PDFDeferredDeletion::isRetired(this))
        {
            m_isUpdateQueued = true;
            QMetaObject::invokeMethod(this, &PDFAppEditContentTagRow::onQueuedUpdate, Qt::QueuedConnection);
        }
    }

    void onQueuedUpdate()
    {
        m_isUpdateQueued = false;
        if (!PDFDeferredDeletion::isRetired(this))
        {
            updateRow();
        }
    }

    void onModelChanged(const PDFContentChange& change)
    {
        Q_UNUSED(change);
        onChanged();
    }

    void onOptionChanged(const QString& name)
    {
        if (name == QLatin1StringView(PDFAppEditContentOptions::LEFT_TAB))
        {
            onChanged();
        }
    }

    void onSessionReplaced()
    {
        connectSession();
        if (m_context)
        {
            Helper::ensureModel(m_context.data());
        }
        onChanged();
    }

    QPointer<PDFAppEditContentContext> m_context;
    PDFComboBox* m_combo = nullptr;
    PDFLabel* m_note = nullptr;
    QString m_shownValue;               ///< The value of the objects, which the combo shows (empty: Mixed)
    bool m_isUpdateQueued = false;
};

// ---------------------------------------------------------------------------------------------------------------------
//  The entries
// ---------------------------------------------------------------------------------------------------------------------

/// The card Tag: elements are selected in the tab Structure; it stands alone
class PDFAppEditContentTagCardEntry : public PDFAppEditContentCardEntry
{
public:
    virtual QString getId() const override { return QLatin1String(PDFAppEditContentCardIds::TAG); }

    virtual bool isShown(const PDFAppEditContentContext* context) const override
    {
        return PDFAppEditContentCardTools::isSelectionStateShown(context) && context->getStructureSelection().isElements() &&
               !PDFAppEditContentTagCardsHelper::getElements(context, PDFAppEditContentTagCardsHelper::getModel(context).get()).empty();
    }

    virtual bool isExclusive(const PDFAppEditContentContext* context) const override
    {
        Q_UNUSED(context);
        return true;
    }

    virtual PDFAppEditContentCard* createCard(PDFAppEditContentContext* context, QWidget* parent) const override { return new PDFAppEditContentTagCard(context, parent); }
};

/// The card Artifact: the row Artifacts is selected in the tab Structure; it stands alone
class PDFAppEditContentArtifactCardEntry : public PDFAppEditContentCardEntry
{
public:
    virtual QString getId() const override { return QLatin1String(PDFAppEditContentCardIds::ARTIFACT); }

    virtual bool isShown(const PDFAppEditContentContext* context) const override
    {
        return PDFAppEditContentCardTools::isSelectionStateShown(context) && context->getStructureSelection().isArtifacts();
    }

    virtual bool isExclusive(const PDFAppEditContentContext* context) const override
    {
        Q_UNUSED(context);
        return true;
    }

    virtual PDFAppEditContentCard* createCard(PDFAppEditContentContext* context, QWidget* parent) const override { return new PDFAppEditContentArtifactCard(context, parent); }
};

/// The card Actions of a selection of content objects: shown while the tab Structure is the current left tab
class PDFAppEditContentTagActionsCardEntry : public PDFAppEditContentCardEntry
{
public:
    virtual QString getId() const override { return QLatin1String(PDFAppEditContentCardIds::TAG_ACTIONS); }

    virtual bool isShown(const PDFAppEditContentContext* context) const override
    {
        const PDFAppEditContentOptions* options = context ? context->getOptions() : nullptr;
        return PDFAppEditContentCardTools::isSelectionStateShown(context) && context->getSelection() && !context->getSelection()->isEmpty() && options &&
               options->getValue(QString::fromLatin1(PDFAppEditContentOptions::LEFT_TAB)).toString() == QLatin1StringView(PDFAppEditContentTabEntry::TAB_STRUCTURE);
    }

    virtual PDFAppEditContentCard* createCard(PDFAppEditContentContext* context, QWidget* parent) const override { return new PDFAppEditContentTagActionsCard(context, parent); }
};

/// The row Tag of the card Layer and tag (in every tab)
class PDFAppEditContentTagRowEntry : public PDFAppEditContentCardRowEntry
{
public:
    virtual QString getId() const override { return QStringLiteral("tag"); }
    virtual QString getCardId() const override { return QLatin1String(PDFAppEditContentCardIds::LAYER_AND_TAG); }
    virtual int getOrder() const override { return 100; }
    virtual QWidget* createRow(PDFAppEditContentContext* context, QWidget* parent) const override { return new PDFAppEditContentTagRow(context, parent); }
};

/// The service of the cards of the tags
class PDFAppEditContentTagServiceEntry : public PDFAppEditContentServiceEntry
{
public:
    virtual QString getId() const override { return QLatin1String(PDFAppEditContentTagCards::SERVICE_ID); }

    virtual QObject* createService(PDFAppEditContentContext* context, QObject* parent) const override
    {
        return new PDFAppEditContentTagService(context, parent);
    }
};

/// The outline of the content of a selected tag or of the artifacts
class PDFAppEditContentTagOutlineEntry : public PDFAppEditContentOverlayEntry
{
public:
    virtual QString getId() const override { return QStringLiteral("tag-outline"); }
    virtual PDFAppEditContentSceneLayer getLayer() const override { return PDFAppEditContentSceneLayer::Markers; }

    virtual QGraphicsItem* createOverlay(PDFAppEditContentContext* context, PDFAppEditContentScene* scene) const override
    {
        PDFAppEditContentTagOutlineItem* item = new PDFAppEditContentTagOutlineItem(context, scene);
        item->m_link = new PDFAppEditContentTagOutlineLink(item, context, scene);
        item->refresh();
        return item;
    }
};

/// The actions of the tags: Tag as (the submenu of the context menu, the buttons Tag as..., the row Tag), Mark as
/// Artifact, Untag, Remove Tag, Select on Page of the card Tag and of the card Artifact
class PDFAppEditContentTagActionEntry : public PDFAppEditContentDescribedActionEntry
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentTagActionEntry)

public:
    using D = PDFAppEditContentActionDescriptor;
    using Helper = PDFAppEditContentTagCardsHelper;

    enum class Kind
    {
        TagAs,
        MarkArtifact,
        Untag,
        Remove,
        SelectOnPage,
        ArtifactSelectOnPage
    };

    PDFAppEditContentTagActionEntry(Kind kind, PDFAppEditContentActionDescriptor descriptor) :
        PDFAppEditContentDescribedActionEntry(std::move(descriptor)),
        m_kind(kind)
    {
    }

    static void registerAll(PDFAppEditContentRegistry* registry)
    {
        const PDFAppEditContentTranslateFunction translate = &PDFAppEditContentTagActionEntry::tr;

        // Tag as: the last row of the context menu, after Move to Layer (edit-content-v2-objects-context-menu); the
        // rows of the menu of a tag row (TAG_ROW of the tab Structure): Select on Page, then Remove Tag
        registry->addAction(std::make_unique<PDFAppEditContentTagActionEntry>(Kind::TagAs, D{
            .id = PDFAppEditContentActionIds::TAG_AS, .translate = translate, .title = QT_TR_NOOP("Tag as"), .iconName = "structure-tag",
            .placements = { D::placement(PDFAppEditContentMenuIds::CONTEXT, PDFAppEditContentMenuIds::GROUP_ASSIGN, 200) } }));
        registry->addAction(std::make_unique<PDFAppEditContentTagActionEntry>(Kind::MarkArtifact, D{
            .id = PDFAppEditContentActionIds::MARK_ARTIFACT, .translate = translate, .title = QT_TR_NOOP("Mark as Artifact"), .iconName = "artifact" }));
        registry->addAction(std::make_unique<PDFAppEditContentTagActionEntry>(Kind::Untag, D{
            .id = PDFAppEditContentActionIds::UNTAG, .translate = translate, .title = QT_TR_NOOP("Untag") }));
        registry->addAction(std::make_unique<PDFAppEditContentTagActionEntry>(Kind::SelectOnPage, D{
            .id = PDFAppEditContentActionIds::TAG_SELECT_ON_PAGE, .translate = translate, .title = QT_TR_NOOP("Select on Page"), .iconName = "select-all",
            .placements = { D::placement(PDFAppEditContentMenuIds::TAG_ROW, 200, 100) } }));
        registry->addAction(std::make_unique<PDFAppEditContentTagActionEntry>(Kind::Remove, D{
            .id = PDFAppEditContentActionIds::TAG_REMOVE, .translate = translate, .title = QT_TR_NOOP("Remove Tag"), .iconName = "trash",
            .placements = { D::placement(PDFAppEditContentMenuIds::TAG_ROW, 300, 100) } }));
        registry->addAction(std::make_unique<PDFAppEditContentTagActionEntry>(Kind::ArtifactSelectOnPage, D{
            .id = PDFAppEditContentActionIds::ARTIFACT_SELECT_ON_PAGE, .translate = translate, .title = QT_TR_NOOP("Select on Page"), .iconName = "select-all" }));
    }

    virtual bool isVisible(const PDFAppEditContentContext* context) const override
    {
        switch (m_kind)
        {
            case Kind::Remove:
            case Kind::SelectOnPage:
                return context && context->getStructureSelection().isElements();
            case Kind::TagAs:
            case Kind::MarkArtifact:
            case Kind::Untag:
            case Kind::ArtifactSelectOnPage:
                return context != nullptr;
        }
        return false;
    }

    virtual bool isEnabled(const PDFAppEditContentContext* context) const override
    {
        if (!context)
        {
            return false;
        }
        switch (m_kind)
        {
            case Kind::TagAs:
            case Kind::MarkArtifact:
            case Kind::Untag:
                // The core tags the content of a page only: inside of a form or a pattern cell the actions are disabled
                return context->isEditingAllowed() && Helper::isPageEdited(context) && !PDFAppEditContentTagCards::getTagTargets(context).empty();
            case Kind::Remove:
                return context->isEditingAllowed() && !Helper::getElements(context, Helper::getModel(context).get()).empty();
            case Kind::SelectOnPage:
                return !context->isPreviewActive() && !PDFAppEditContentTagCards::getElementNodes(context, 1).empty();
            case Kind::ArtifactSelectOnPage:
                return !context->isPreviewActive() && context->getStructureSelection().isArtifacts() && !Helper::getArtifactNodes(context).empty();
        }
        return false;
    }

    virtual std::vector<PDFAppEditContentActionChoice> getChoices(const PDFAppEditContentContext* context) const override
    {
        return m_kind == Kind::TagAs ? PDFAppEditContentTagCards::getTagAsChoices(context) : std::vector<PDFAppEditContentActionChoice>();
    }

    virtual void trigger(PDFAppEditContentContext* context) const override
    {
        // Each runs ONE command (one step of undo) or changes the selection; the context may be closed afterwards
        switch (m_kind)
        {
            case Kind::TagAs:
                // A submenu: the choices run
                break;

            case Kind::MarkArtifact:
            {
                std::vector<PDFContentNodeReference> nodes = PDFAppEditContentTagCards::getTagTargets(context);
                if (!nodes.empty())
                {
                    context->execute(PDFContentStructureCommands::createMarkArtifact(std::move(nodes), QByteArray(), QByteArray()));
                }
                break;
            }

            case Kind::Untag:
            {
                std::vector<PDFContentNodeReference> nodes = PDFAppEditContentTagCards::getTagTargets(context);
                if (!nodes.empty())
                {
                    context->execute(PDFContentStructureCommands::createUntag(std::move(nodes)));
                }
                break;
            }

            case Kind::Remove:
            {
                // DeleteTag "content" (the decision of the coordinator: no question); afterwards the parent of the first
                // removed element is the structure selection, when it is no root
                const PDFContentStructureModelPointer model = Helper::getModel(context);
                std::vector<PDFContentStructureElementId> elements = Helper::getElements(context, model.get());
                if (elements.empty())
                {
                    break;
                }
                const PDFContentStructureElementId parent = model->getElement(elements.front())->parent;
                QPointer<PDFAppEditContentContext> guard(context);
                if (context->execute(PDFContentStructureCommands::createDeleteTag(std::move(elements), PDFContentStructureChange::Removal::DetachContent)) && guard &&
                    !PDFDeferredDeletion::isRetired(context))
                {
                    context->setStructureSelection(parent > 0 ? PDFAppEditContentStructureSelection::createElements({ parent }) : PDFAppEditContentStructureSelection());
                }
                break;
            }

            case Kind::SelectOnPage:
            {
                // The objects of the elements and of their descendants become the selection (the context then clears the
                // structure selection)
                const std::vector<PDFContentNodeReference> nodes = PDFAppEditContentTagCards::getElementNodes(context, std::numeric_limits<size_t>::max());
                if (!nodes.empty() && context->getSelection())
                {
                    context->getSelection()->setNodes(nodes);
                }
                break;
            }

            case Kind::ArtifactSelectOnPage:
            {
                const std::vector<PDFContentNodeReference> nodes = Helper::getArtifactNodes(context);
                if (!nodes.empty() && context->getSelection())
                {
                    context->getSelection()->setNodes(nodes);
                }
                break;
            }
        }
    }

    virtual void triggerChoice(PDFAppEditContentContext* context, const QString& choiceId) const override
    {
        if (m_kind != Kind::TagAs || !context)
        {
            return;
        }

        if (choiceId == QLatin1StringView(PDFAppEditContentTagCards::CHOICE_MORE))
        {
            // The list of all the offered types in a popup menu of the tool, where the pointer is (no dialog)
            if (PDFAppEditContentTagService* service = PDFAppEditContentTagService::find(context))
            {
                service->openMoreTypesMenu(QCursor::pos());
            }
            return;
        }

        std::vector<PDFContentNodeReference> nodes = PDFAppEditContentTagCards::getTagTargets(context);
        if (nodes.empty())
        {
            return;
        }

        // One command; the structure selection is not changed (the objects stay selected). The last call.
        if (choiceId == QLatin1StringView(PDFAppEditContentTagCards::CHOICE_ARTIFACT))
        {
            context->execute(PDFContentStructureCommands::createMarkArtifact(std::move(nodes), QByteArray(), QByteArray()));
        }
        else if (choiceId.startsWith(QLatin1StringView(PDFAppEditContentTagCards::CHOICE_TYPE_PREFIX)))
        {
            const QByteArray type = choiceId.mid(qsizetype(qstrlen(PDFAppEditContentTagCards::CHOICE_TYPE_PREFIX))).toLatin1();
            context->execute(PDFContentStructureCommands::createTagContent(std::move(nodes), type));
        }
    }

private:
    Kind m_kind;
};

void PDFAppEditContentTagCards::registerParts(PDFAppEditContentRegistry* registry)
{
    registry->addService(std::make_unique<PDFAppEditContentTagServiceEntry>());
    registry->addOverlay(std::make_unique<PDFAppEditContentTagOutlineEntry>());
    registry->addCard(std::make_unique<PDFAppEditContentTagCardEntry>());
    registry->addCard(std::make_unique<PDFAppEditContentArtifactCardEntry>());
    registry->addCard(std::make_unique<PDFAppEditContentTagActionsCardEntry>());
    registry->addCardRow(std::make_unique<PDFAppEditContentTagRowEntry>());
    PDFAppEditContentTagActionEntry::registerAll(registry);
}

}   // namespace pdf

#include "moc_pdfappeditcontentcards_tag.cpp"
