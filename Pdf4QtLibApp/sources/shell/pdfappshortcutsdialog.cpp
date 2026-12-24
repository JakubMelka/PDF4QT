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

#include "pdfappshortcutsdialog.h"

#include "pdfappcontext.h"
#include "pdfappdocumenttoolbar.h"
#include "pdfapplocale.h"
#include "pdfappmainwindow.h"
#include "pdfapppagelayout.h"
#include "pdfapproute.h"
#include "pdfapptab.h"
#include "pdfappworkspace.h"
#include "pdfcomponentbadges.h"
#include "pdfcomponentbuttons.h"
#include "pdfcomponentpainter.h"
#include "pdfdatabasenotifier.h"
#include "pdfdeferreddeletion.h"
#include "pdfshortcutrepository.h"
#include "pdfstylepainter.h"
#include "pdfthemefonts.h"
#include "pdfthememanager.h"

#include <QAccessible>
#include <QAccessibleWidget>
#include <QCoreApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QPainter>
#include <QScrollBar>
#include <QStyle>
#include <QVBoxLayout>

#include <algorithm>
#include <utility>

namespace pdf
{

/// Metrics and fonts of the dialog (frames shortcuts-dialog-*)
class PDFAppShortcutsDialogHelper
{
public:
    PDFAppShortcutsDialogHelper() = delete;

    // Row
    static constexpr int CAP_HEIGHT = 20;
    static constexpr int CAP_MINIMUM_WIDTH = 24;
    static constexpr int CAP_PADDING = 6;
    static constexpr int CAP_GAP = 4;
    static constexpr int CAP_RADIUS = 4;
    static constexpr int WORD_GAP = 6;
    static constexpr int TEXT_GAP = 8;
    static constexpr int DOT_SIZE = 6;

    // List
    static constexpr int COLUMN_GAP = 32;
    static constexpr int GROUP_GAP = 18;
    static constexpr int GROUP_HEAD_HEIGHT = 27;    // title 16, gap 6, line 1, gap 4
    static constexpr int GROUP_TITLE_HEIGHT = 16;
    static constexpr int GROUP_LINE_TOP = 22;
    static constexpr int CARD_PADDING = 17;         // the border and 16
    static constexpr int CARD_PADDING_BOTTOM = 13;
    static constexpr int CARD_RADIUS = 12;
    static constexpr int CARD_HEAD_HEIGHT = 28;
    static constexpr int CARD_HEAD_GAP = 14;
    static constexpr int BADGE_GAP = 10;
    static constexpr int SECTION_GAP = 20;
    static constexpr int GENERAL_HEAD_HEIGHT = 18;

    static QFont getActionFont() { return PDFThemeFonts::getFont(PDFThemeFonts::Role::Body); }
    static QFont getNoteFont() { return PDFThemeFonts::getFont(PDFThemeFonts::Role::CaptionRegular); }
    static QFont getCapFont() { return PDFThemeFonts::getFont(QFont::Medium, 12); }
    static QFont getGroupFont() { return PDFThemeFonts::getFont(QFont::DemiBold, 13); }
    static QFont getSectionFont() { return PDFThemeFonts::getFont(QFont::DemiBold, 14); }

    static int getTextWidth(const QString& text, const QFont& font) { return qCeil(PDFStylePainter::textWidth(text, font)); }

    static int getCapWidth(const QString& text) { return qMax(int(CAP_MINIMUM_WIDTH), getTextWidth(text, getCapFont()) + 2 * CAP_PADDING); }

    /// A title at the leading side and a note at the trailing side of a head; the title has the precedence
    static void paintHeadTexts(QPainter* painter, const PDFComponentPainter::State& state, const QRect& outer, const QRect& rect,
                               const QString& title, const QFont& titleFont, const QString& note)
    {
        const int titleWidth = qMin(getTextWidth(title, titleFont) + 1, rect.width());
        PDFComponentPainter::drawElidedText(painter, state, state.visualRect(outer, QRectF(rect.left(), rect.top(), titleWidth, rect.height())), title, titleFont, PDFThemeColors::TextPrimary);
        const int noteLeft = rect.left() + titleWidth + TEXT_GAP;
        if (!note.isEmpty() && noteLeft < rect.right())
        {
            PDFComponentPainter::drawElidedText(painter, state, state.visualRect(outer, QRectF(noteLeft, rect.top(), rect.left() + rect.width() - noteLeft, rect.height())),
                                                note, getNoteFont(), PDFThemeColors::TextMuted, PDFComponentPainter::TextKind::Interface, true);
        }
    }

    /// The rows are the items of a list for assistive technologies (a plain widget is no list)
    static QAccessibleInterface* createAccessible(const QString& className, QObject* object)
    {
        if (className == QLatin1String(PDFAppShortcutRow::staticMetaObject.className()))
        {
            return new QAccessibleWidget(qobject_cast<QWidget*>(object), QAccessible::ListItem);
        }
        if (className == QLatin1String(PDFAppShortcutListView::staticMetaObject.className()))
        {
            return new QAccessibleWidget(qobject_cast<QWidget*>(object), QAccessible::List);
        }
        return nullptr;
    }
};

/// Registration of the accessible interfaces (once, at the first list; removed, while the application lives)
class PDFAppShortcutsAccessibleRegistration
{
public:
    PDFAppShortcutsAccessibleRegistration()
    {
        QAccessible::installFactory(&PDFAppShortcutsDialogHelper::createAccessible);
    }

    ~PDFAppShortcutsAccessibleRegistration()
    {
        if (QCoreApplication::instance())
        {
            QAccessible::removeFactory(&PDFAppShortcutsDialogHelper::createAccessible);
        }
    }

    PDFAppShortcutsAccessibleRegistration(const PDFAppShortcutsAccessibleRegistration&) = delete;
    PDFAppShortcutsAccessibleRegistration& operator=(const PDFAppShortcutsAccessibleRegistration&) = delete;

    static void install()
    {
        static PDFAppShortcutsAccessibleRegistration registration;
        Q_UNUSED(registration);
    }
};

/// The dot of the legend, the same as in the rows
class PDFAppShortcutsLegendDot : public QWidget
{
public:
    explicit PDFAppShortcutsLegendDot(QWidget* parent) :
        QWidget(parent)
    {
        setFixedSize(PDFAppShortcutsDialogHelper::DOT_SIZE, PDFAppShortcutsDialogHelper::DOT_SIZE);
        setAttribute(Qt::WA_TransparentForMouseEvents);
    }

protected:
    virtual void paintEvent(QPaintEvent* event) override
    {
        Q_UNUSED(event);

        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        PDFStylePainter::fillEllipse(&painter, QRectF(rect()), PDFStylePainter::color(PDFThemeColors::BgAccent));
    }
};

// ----------------------------------------------------------- PDFAppShortcutRow

PDFAppShortcutRow::PDFAppShortcutRow(PDFAppShortcutListView* list) :
    BaseClass(list),
    m_matcher(QString())
{
    setObjectName(QStringLiteral("shortcutRow"));
    PDFDeferredDeletion::connect(PDFThemeManager::getInstance(), &PDFThemeManager::themeChanged, this, qOverload<>(&PDFAppShortcutRow::update));
}

PDFAppShortcutRow::~PDFAppShortcutRow() = default;

void PDFAppShortcutRow::setItem(const PDFAppShortcutItem& item, const QString& groupText, const PDFAppShortcutMatcher& matcher)
{
    m_item = item;
    m_matcher = matcher;
    setAccessibleName(item.getAccessibleName());
    setAccessibleDescription(groupText);
    updateLayout();
    update();
}

QList<QRect> PDFAppShortcutRow::getCapRects() const
{
    QList<QRect> rects;
    for (const Part& part : m_parts)
    {
        if (part.isCap)
        {
            rects << part.rect;
        }
    }
    return rects;
}

bool PDFAppShortcutRow::isCapHighlighted(int index) const
{
    for (const Part& part : m_parts)
    {
        if (part.isCap && index-- == 0)
        {
            return part.isHighlighted;
        }
    }
    return false;
}

void PDFAppShortcutRow::updateLayout()
{
    using Helper = PDFAppShortcutsDialogHelper;

    // The caps one after another from 0, then moved to the trailing side
    m_parts.clear();
    const int capTop = (height() - Helper::CAP_HEIGHT) / 2;
    int left = 0;
    for (size_t wayIndex = 0; wayIndex < m_item.keys.size(); ++wayIndex)
    {
        const PDFAppShortcutKeys& way = m_item.keys[wayIndex];
        if (wayIndex > 0)
        {
            Part part;
            part.text = tr("or", "between two shortcuts of one action");
            const int width = Helper::getTextWidth(part.text, Helper::getNoteFont());
            left += Helper::WORD_GAP - Helper::CAP_GAP;
            part.rect = QRect(left, 0, width, height());
            left += width + Helper::WORD_GAP;
            m_parts.push_back(std::move(part));
        }
        for (size_t strokeIndex = 0; strokeIndex < way.strokes.size(); ++strokeIndex)
        {
            const std::vector<PDFAppShortcutCap>& stroke = way.strokes[strokeIndex];
            if (strokeIndex > 0)
            {
                Part part;
                part.text = QStringLiteral(",");
                const int width = Helper::getTextWidth(part.text, Helper::getNoteFont());
                part.rect = QRect(left, 0, width, height());
                left += width + Helper::CAP_GAP;
                m_parts.push_back(std::move(part));
            }
            const bool isStrokeFound = m_matcher.matchesStroke(stroke);
            for (const PDFAppShortcutCap& cap : stroke)
            {
                Part part;
                part.isCap = true;
                part.isHighlighted = isStrokeFound && m_matcher.matchesCap(cap);
                part.text = cap.text;
                part.rect = QRect(left, capTop, Helper::getCapWidth(cap.text), Helper::CAP_HEIGHT);
                left += part.rect.width() + Helper::CAP_GAP;
                m_parts.push_back(std::move(part));
            }
        }
    }

    const int capsWidth = qMax(0, left - Helper::CAP_GAP);
    const bool isRightToLeft = layoutDirection() == Qt::RightToLeft;
    const int capsLeft = isRightToLeft ? int(INSET) : width() - INSET - capsWidth;
    for (Part& part : m_parts)
    {
        part.rect.translate(capsLeft, 0);
    }

    // The texts in the left-to-right layout between the edge and the caps (with the dot of a changed shortcut)
    int textRight = width() - INSET - capsWidth - Helper::TEXT_GAP;
    m_dotRect = QRect();
    if (m_item.isChanged)
    {
        const QRect dotRect(textRight - Helper::DOT_SIZE, (height() - Helper::DOT_SIZE) / 2, Helper::DOT_SIZE, Helper::DOT_SIZE);
        m_dotRect = QStyle::visualRect(layoutDirection(), rect(), dotRect);
        textRight = dotRect.left() - Helper::TEXT_GAP;
    }

    const QFont actionFont = Helper::getActionFont();
    const int availableWidth = qMax(0, textRight - INSET);
    const int titleWidth = qMin(Helper::getTextWidth(m_item.title, actionFont) + 1, availableWidth);
    m_shownTitle = PDFComponentPainter::elidedTextOfKind(m_item.title, actionFont, titleWidth, PDFComponentPainter::TextKind::Interface);
    m_titleRect = QStyle::visualRect(layoutDirection(), rect(), QRect(INSET, 0, titleWidth, height()));

    m_shownReason.clear();
    m_reasonRect = QRect();
    const bool hasReason = !m_item.isAvailable && !m_item.isReasonInNote && !m_item.reason.isEmpty();
    const int reasonLeft = INSET + titleWidth + Helper::TEXT_GAP;
    if (hasReason && reasonLeft < textRight)
    {
        const QRect reasonRect(reasonLeft, 0, textRight - reasonLeft, height());
        m_shownReason = PDFComponentPainter::elidedTextOfKind(m_item.reason, Helper::getNoteFont(), reasonRect.width(), PDFComponentPainter::TextKind::Interface);
        m_reasonRect = QStyle::visualRect(layoutDirection(), rect(), reasonRect);
    }

    // What the row does not show whole, and the default of a changed shortcut
    QStringList toolTip;
    if (m_shownTitle != m_item.title)
    {
        toolTip << m_item.title;
    }
    if (hasReason && m_shownReason != m_item.reason)
    {
        toolTip << m_item.reason;
    }
    if (m_item.isChanged)
    {
        toolTip << m_item.getChangedText();
    }
    setToolTip(toolTip.join(QLatin1Char('\n')));
}

void PDFAppShortcutRow::paintEvent(QPaintEvent* event)
{
    using Helper = PDFAppShortcutsDialogHelper;
    Q_UNUSED(event);

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const PDFComponentPainter::State state(QStyle::State_Enabled, layoutDirection());
    const PDFComponentPainter::DirectionGuard directionGuard(&painter, state);

    PDFComponentPainter::drawElidedText(&painter, state, QRectF(m_titleRect), m_item.title, Helper::getActionFont(),
                                        m_item.isAvailable ? PDFThemeColors::TextPrimary : PDFThemeColors::TextDisabled);
    if (!m_reasonRect.isEmpty())
    {
        PDFComponentPainter::drawElidedText(&painter, state, QRectF(m_reasonRect), m_item.reason, Helper::getNoteFont(), PDFThemeColors::TextMuted);
    }
    if (!m_dotRect.isEmpty())
    {
        PDFStylePainter::fillEllipse(&painter, QRectF(m_dotRect), PDFStylePainter::color(PDFThemeColors::BgAccent));
    }

    const PDFStylePainter::Radii radii{ qreal(Helper::CAP_RADIUS) };
    for (const Part& part : m_parts)
    {
        const QRectF partRect(part.rect);
        if (!part.isCap)
        {
            PDFStylePainter::text(&painter, partRect, Qt::AlignCenter | Qt::TextSingleLine, part.text, Helper::getNoteFont(), PDFStylePainter::color(PDFThemeColors::TextMuted));
            continue;
        }

        // A gray row keeps the look of its caps, a found key has only the border: it does not look like one that works
        const bool isFilled = part.isHighlighted && m_item.isAvailable;
        PDFStylePainter::fill(&painter, partRect, radii, isFilled ? PDFThemeColors::BgSurface : PDFThemeColors::BgSubtle);
        if (isFilled)
        {
            PDFStylePainter::fill(&painter, partRect, radii, PDFThemeColors::BgAccentSubtle);
        }
        PDFStylePainter::strokeInside(&painter, partRect, radii, part.isHighlighted ? PDFThemeColors::IconAccent : PDFThemeColors::BorderDefault);

        // The name of a key is never mirrored: a right-to-left text would paint "]" as "[", which is another key
        const PDFComponentPainter::DirectionGuard capGuard(&painter, PDFComponentPainter::State(QStyle::State_Enabled, Qt::LeftToRight));
        const PDFThemeColors::Color textColor = isFilled ? PDFThemeColors::TextAccent : (m_item.isAvailable ? PDFThemeColors::TextSecondary : PDFThemeColors::TextMuted);
        PDFStylePainter::text(&painter, partRect, Qt::AlignCenter | Qt::TextSingleLine, part.text, Helper::getCapFont(), PDFStylePainter::color(textColor));
    }

    if (hasFocus())
    {
        PDFStylePainter::focusRing(&painter, QRectF(rect()).adjusted(2.0, 2.0, -2.0, -2.0), radii, false);
    }
}

void PDFAppShortcutRow::resizeEvent(QResizeEvent* event)
{
    BaseClass::resizeEvent(event);
    updateLayout();
}

void PDFAppShortcutRow::changeEvent(QEvent* event)
{
    BaseClass::changeEvent(event);
    if (event->type() == QEvent::LayoutDirectionChange)
    {
        updateLayout();
        update();
    }
}

void PDFAppShortcutRow::focusInEvent(QFocusEvent* event)
{
    BaseClass::focusInEvent(event);
    update();
}

void PDFAppShortcutRow::focusOutEvent(QFocusEvent* event)
{
    BaseClass::focusOutEvent(event);
    update();
}

// ------------------------------------------------------ PDFAppShortcutListView

PDFAppShortcutListView::PDFAppShortcutListView(QWidget* parent) :
    BaseClass(parent)
{
    setObjectName(QStringLiteral("shortcutList"));
    PDFAppShortcutsAccessibleRegistration::install();
    PDFDeferredDeletion::connect(PDFThemeManager::getInstance(), &PDFThemeManager::themeChanged, this, qOverload<>(&PDFAppShortcutListView::update));
}

PDFAppShortcutListView::~PDFAppShortcutListView() = default;

QList<PDFAppShortcutRow*> PDFAppShortcutListView::getRows() const
{
    QList<PDFAppShortcutRow*> rows;
    for (size_t i = 0; i < m_rowRects.size() && i < m_rows.size(); ++i)
    {
        if (m_rows[i])
        {
            rows << m_rows[i].data();
        }
    }
    return rows;
}

PDFAppShortcutRow* PDFAppShortcutListView::findRow(const QString& title) const
{
    for (PDFAppShortcutRow* row : getRows())
    {
        if (row->getItem().title == title)
        {
            return row;
        }
    }
    return nullptr;
}

QRect PDFAppShortcutListView::getToolCardRect() const
{
    for (const Decoration& decoration : m_decorations)
    {
        if (decoration.kind == Decoration::Kind::ToolCard)
        {
            return getVisualRect(decoration.rect);
        }
    }
    return QRect();
}

QRect PDFAppShortcutListView::getVisualRect(const QRect& rect) const
{
    return QStyle::visualRect(layoutDirection(), this->rect(), rect);
}

int PDFAppShortcutListView::getFocusedIndex() const
{
    const QList<PDFAppShortcutRow*> rows = getRows();
    for (int i = 0; i < rows.size(); ++i)
    {
        if (rows[i]->hasFocus())
        {
            return i;
        }
    }
    return -1;
}

int PDFAppShortcutListView::layoutGroups(const std::vector<PDFAppShortcutGroup>& groups, const PDFAppShortcutMatcher& matcher, const std::vector<QRect>& columns, int top)
{
    using Helper = PDFAppShortcutsDialogHelper;

    // Every group goes to the shorter column, a tie to the left one
    std::vector<int> bottoms(columns.size(), top);
    std::vector<std::vector<std::pair<const PDFAppShortcutGroup*, int>>> columnGroups(columns.size());
    for (const PDFAppShortcutGroup& group : groups)
    {
        const size_t column = size_t(std::distance(bottoms.begin(), std::min_element(bottoms.begin(), bottoms.end())));
        const int groupTop = bottoms[column] + (bottoms[column] > top ? int(Helper::GROUP_GAP) : 0);
        columnGroups[column].emplace_back(&group, groupTop);
        bottoms[column] = groupTop + Helper::GROUP_HEAD_HEIGHT + int(group.items.size()) * PDFAppShortcutRow::HEIGHT;
    }

    // The rows in the order of the columns, as the arrows go through them
    for (size_t column = 0; column < columns.size(); ++column)
    {
        const QRect& columnRect = columns[column];
        for (const auto& [group, groupTop] : columnGroups[column])
        {
            Decoration head;
            head.kind = Decoration::Kind::GroupHead;
            head.rect = QRect(columnRect.left(), groupTop, columnRect.width(), Helper::GROUP_HEAD_HEIGHT);
            head.title = group->title;
            head.note = group->note;
            m_decorations.push_back(std::move(head));

            const QString groupText = group->note.isEmpty() ? group->title : tr("%1, %2", "title and note of a group").arg(group->title, group->note);
            int rowTop = groupTop + Helper::GROUP_HEAD_HEIGHT;
            for (const PDFAppShortcutItem& item : group->items)
            {
                const size_t index = m_rowRects.size();
                m_rowRects.emplace_back(columnRect.left() - PDFAppShortcutRow::INSET, rowTop, columnRect.width() + 2 * PDFAppShortcutRow::INSET, PDFAppShortcutRow::HEIGHT);
                if (index >= m_rows.size())
                {
                    // A new widget is the last one for Tab: the row goes to the row before it. setTabOrder ignores a
                    // widget without a focus policy, setCurrentRow sets the policies of all rows afterwards.
                    PDFAppShortcutRow* newRow = new PDFAppShortcutRow(this);
                    newRow->setFocusPolicy(Qt::TabFocus);
                    QWidget* previous = m_rows.empty() ? m_tabPredecessor.data() : m_rows.back().data();
                    if (previous)
                    {
                        if (!m_rows.empty())
                        {
                            previous->setFocusPolicy(Qt::TabFocus);
                        }
                        setTabOrder(previous, newRow);
                    }
                    m_rows.emplace_back(newRow);
                }
                if (PDFAppShortcutRow* row = m_rows[index].data())
                {
                    row->setItem(item, groupText, matcher);
                }
                rowTop += PDFAppShortcutRow::HEIGHT;
            }
        }
    }
    return *std::max_element(bottoms.begin(), bottoms.end());
}

void PDFAppShortcutListView::setList(const PDFAppShortcutList& list, const PDFAppShortcutMatcher& matcher, int listWidth)
{
    using Helper = PDFAppShortcutsDialogHelper;

    // The focus stays on its action, when the list changes below it
    const int focusedIndex = getFocusedIndex();
    PDFAppShortcutItem focusedItem;
    if (focusedIndex >= 0)
    {
        focusedItem = m_rows[size_t(focusedIndex)]->getItem();
    }

    m_list = list.filtered(matcher);
    m_listWidth = listWidth;
    m_decorations.clear();
    m_rowRects.clear();

    const int left = PDFAppShortcutRow::INSET;
    m_columnCount = listWidth >= TWO_COLUMNS_WIDTH ? 2 : 1;
    const int columnWidth = m_columnCount == 2 ? (listWidth - Helper::COLUMN_GAP) / 2 : listWidth;
    std::vector<QRect> columns = { QRect(left, 0, columnWidth, 1) };
    if (m_columnCount == 2)
    {
        columns.emplace_back(left + columnWidth + Helper::COLUMN_GAP, 0, columnWidth, 1);
    }

    int top = 0;
    if (!m_list.toolGroups.empty())
    {
        // The card of the tool: its columns end in the card, they have the gap of the columns below
        std::vector<QRect> cardColumns = columns;
        cardColumns.front().setLeft(cardColumns.front().left() + Helper::CARD_PADDING);
        cardColumns.back().setRight(cardColumns.back().right() - Helper::CARD_PADDING);

        const size_t cardIndex = m_decorations.size();
        Decoration card;
        card.kind = Decoration::Kind::ToolCard;
        m_decorations.push_back(card);

        Decoration head;
        head.kind = Decoration::Kind::ToolHead;
        head.rect = QRect(left + Helper::CARD_PADDING, Helper::CARD_PADDING, listWidth - 2 * Helper::CARD_PADDING, Helper::CARD_HEAD_HEIGHT);
        head.title = m_list.title;
        head.note = tr("Fixed keys of the tool");
        m_decorations.push_back(std::move(head));

        const int bottom = layoutGroups(m_list.toolGroups, matcher, cardColumns, Helper::CARD_PADDING + Helper::CARD_HEAD_HEIGHT + Helper::CARD_HEAD_GAP);
        top = bottom + Helper::CARD_PADDING_BOTTOM;
        m_decorations[cardIndex].rect = QRect(left, 0, listWidth, top);
        top += Helper::SECTION_GAP;
    }
    if (m_list.isTool && !m_list.groups.empty())
    {
        Decoration head;
        head.kind = Decoration::Kind::GeneralHead;
        head.rect = QRect(left, top, listWidth, Helper::GENERAL_HEAD_HEIGHT);
        head.title = tr("General shortcuts");
        head.note = tr("Can be changed in Settings");
        m_decorations.push_back(std::move(head));
        top += Helper::GENERAL_HEAD_HEIGHT + Helper::GROUP_GAP;
    }
    if (!m_list.groups.empty())
    {
        top = layoutGroups(m_list.groups, matcher, columns, top);
    }

    setMinimumHeight(top);
    placeRows();
    update();

    int currentRow = 0;
    if (focusedIndex >= 0)
    {
        const QList<PDFAppShortcutRow*> rows = getRows();
        for (int i = 0; i < rows.size(); ++i)
        {
            if (rows[i]->getItem().commandId == focusedItem.commandId && rows[i]->getItem().title == focusedItem.title)
            {
                currentRow = i;
                break;
            }
        }
    }
    setCurrentRow(currentRow);
    if (focusedIndex >= 0 && !m_rowRects.empty())
    {
        focusCurrentRow(Qt::OtherFocusReason);
    }
}

void PDFAppShortcutListView::placeRows()
{
    for (size_t i = 0; i < m_rows.size(); ++i)
    {
        PDFAppShortcutRow* row = m_rows[i].data();
        if (!row)
        {
            continue;
        }
        if (i < m_rowRects.size())
        {
            row->setGeometry(getVisualRect(m_rowRects[i]));
            row->show();
        }
        else
        {
            row->hide();
        }
    }
}

void PDFAppShortcutListView::setCurrentRow(int index)
{
    // One stop of Tab: the current row; the others take the focus by the arrows only
    m_currentRow = qBound(0, index, qMax(0, int(m_rowRects.size()) - 1));
    for (size_t i = 0; i < m_rows.size(); ++i)
    {
        if (m_rows[i])
        {
            m_rows[i]->setFocusPolicy(int(i) == m_currentRow && i < m_rowRects.size() ? Qt::TabFocus : Qt::NoFocus);
        }
    }
}

bool PDFAppShortcutListView::focusCurrentRow(Qt::FocusReason reason)
{
    PDFAppShortcutRow* row = size_t(m_currentRow) < m_rowRects.size() ? m_rows[size_t(m_currentRow)].data() : nullptr;
    if (!row)
    {
        return false;
    }
    row->setFocus(reason);
    return true;
}

void PDFAppShortcutListView::moveCurrentRow(int index)
{
    setCurrentRow(index);
    focusCurrentRow(Qt::OtherFocusReason);
}

void PDFAppShortcutListView::keyPressEvent(QKeyEvent* event)
{
    const int current = getFocusedIndex();
    if (current < 0 || (event->modifiers() & ~Qt::KeypadModifier) != Qt::NoModifier)
    {
        BaseClass::keyPressEvent(event);
        return;
    }

    const int lastRow = int(m_rowRects.size()) - 1;
    const int pageRows = qMax(1, (parentWidget() ? parentWidget()->height() : height()) / PDFAppShortcutRow::HEIGHT - 1);
    switch (event->key())
    {
        case Qt::Key_Up:
            moveCurrentRow(current - 1);
            break;
        case Qt::Key_Down:
            moveCurrentRow(current + 1);
            break;
        case Qt::Key_PageUp:
            moveCurrentRow(current - pageRows);
            break;
        case Qt::Key_PageDown:
            moveCurrentRow(current + pageRows);
            break;
        case Qt::Key_Home:
            moveCurrentRow(0);
            break;
        case Qt::Key_End:
            moveCurrentRow(lastRow);
            break;

        case Qt::Key_Left:
        case Qt::Key_Right:
        {
            // The nearest row of the other column
            const QRect currentRect = getVisualRect(m_rowRects[size_t(current)]);
            const bool isLeft = event->key() == Qt::Key_Left;
            int nearest = current;
            int nearestDistance = 0;
            for (int i = 0; i <= lastRow; ++i)
            {
                const QRect rect = getVisualRect(m_rowRects[size_t(i)]);
                const bool isBeside = isLeft ? rect.right() < currentRect.left() : rect.left() > currentRect.right();
                const int distance = qAbs(rect.top() - currentRect.top());
                if (isBeside && (nearest == current || distance < nearestDistance))
                {
                    nearest = i;
                    nearestDistance = distance;
                }
            }
            moveCurrentRow(nearest);
            break;
        }

        default:
            BaseClass::keyPressEvent(event);
            return;
    }
    event->accept();
}

void PDFAppShortcutListView::resizeEvent(QResizeEvent* event)
{
    BaseClass::resizeEvent(event);
    placeRows();
}

void PDFAppShortcutListView::changeEvent(QEvent* event)
{
    BaseClass::changeEvent(event);
    if (event->type() == QEvent::LayoutDirectionChange)
    {
        placeRows();
        update();
    }
}

void PDFAppShortcutListView::paintEvent(QPaintEvent* event)
{
    using Helper = PDFAppShortcutsDialogHelper;

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const PDFComponentPainter::State state(QStyle::State_Enabled, layoutDirection());
    const PDFComponentPainter::DirectionGuard directionGuard(&painter, state);

    for (const Decoration& decoration : m_decorations)
    {
        const QRect visualRect = getVisualRect(decoration.rect);
        if (!event->rect().intersects(visualRect))
        {
            continue;
        }

        switch (decoration.kind)
        {
            case Decoration::Kind::ToolCard:
                PDFStylePainter::strokeInside(&painter, QRectF(visualRect), PDFStylePainter::Radii(qreal(Helper::CARD_RADIUS)), PDFThemeColors::BorderDefault);
                break;

            case Decoration::Kind::ToolHead:
            {
                PDFComponentPainter::ToolBadge badge;
                badge.iconName = m_list.toolIconName;
                badge.hue = m_list.toolHue;
                badge.size = PDFComponentPainter::BadgeSize::Small;
                const int badgeExtent = PDFComponentPainter::getBadgeDiameter(badge.size);
                PDFComponentPainter::paintToolBadge(&painter, QRectF(getVisualRect(QRect(decoration.rect.topLeft(), QSize(badgeExtent, badgeExtent)))), badge, state);
                Helper::paintHeadTexts(&painter, state, rect(), decoration.rect.adjusted(badgeExtent + Helper::BADGE_GAP, 0, 0, 0), decoration.title, Helper::getSectionFont(), decoration.note);
                break;
            }

            case Decoration::Kind::GeneralHead:
                Helper::paintHeadTexts(&painter, state, rect(), decoration.rect, decoration.title, Helper::getSectionFont(), decoration.note);
                break;

            case Decoration::Kind::GroupHead:
            {
                Helper::paintHeadTexts(&painter, state, rect(), QRect(decoration.rect.topLeft(), QSize(decoration.rect.width(), Helper::GROUP_TITLE_HEIGHT)),
                                       decoration.title, Helper::getGroupFont(), decoration.note);
                const QRect line(decoration.rect.left(), decoration.rect.top() + Helper::GROUP_LINE_TOP, decoration.rect.width(), 1);
                PDFStylePainter::fillRect(&painter, QRectF(getVisualRect(line)), PDFThemeColors::BorderDivider);
                break;
            }
        }
    }
}

// ------------------------------------------------------- PDFAppShortcutsDialog

PDFAppShortcutsDialog::PDFAppShortcutsDialog(PDFAppTab* tab, QWidget* parent) :
    BaseClass(PDFThemeIcons::Badge::Neutral, true, QString(), QString(), getCardSize(parent).width(), parent),
    m_tab(tab),
    m_cardSize(getCardSize(parent))
{
    setObjectName(QStringLiteral("shortcutsDialog"));
    setBadgeIconName(QStringLiteral("keyboard"));

    // It asks nothing the window waits for: a document opened meanwhile is opened under it
    setProperty(PDFAppMainWindow::NON_BLOCKING_PROPERTY, true);

    addContent(createSearchRow());

    m_listPlace = new QWidget(this);
    m_listPlace->setObjectName(QStringLiteral("shortcutsListPlace"));
    addContent(m_listPlace);

    // The list lies over its place, wider by the inset of the rows: the focus ring of a row does not touch its text
    m_listView = new PDFAppShortcutListView();
    m_scrollArea = new PDFAppScrollArea(m_listView, this);
    m_scrollArea->setObjectName(QStringLiteral("shortcutsScrollArea"));
    m_scrollArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_emptyState = createEmptyState();
    m_listPlace->installEventFilter(this);

    PDFAppToolbarDivider* divider = new PDFAppToolbarDivider(Qt::Horizontal, 0, 0, PDFThemeColors::BorderDivider, this);
    divider->setObjectName(QStringLiteral("shortcutsDivider"));
    addContent(divider);

    m_legend = new QWidget(this);
    m_legend->setObjectName(QStringLiteral("shortcutsLegend"));
    QHBoxLayout* legendLayout = new QHBoxLayout(m_legend);
    legendLayout->setContentsMargins(0, 0, 0, 0);
    legendLayout->setSpacing(PDFAppShortcutsDialogHelper::TEXT_GAP);
    legendLayout->addWidget(new PDFAppShortcutsLegendDot(m_legend), 0, Qt::AlignVCenter);
    m_legendText = new PDFLabel(QString(), PDFThemeFonts::Role::Small, PDFThemeColors::TextMuted, m_legend);
    legendLayout->addWidget(m_legendText, 0, Qt::AlignVCenter);
    addActionWidget(m_legend);

    m_changeLink = new PDFTextLink(this);
    m_changeLink->setObjectName(QStringLiteral("shortcutsChangeLink"));
    addActionWidget(m_changeLink, ActionPosition::Trailing);
    connect(m_changeLink.data(), &PDFTextLink::clicked, this, &PDFAppShortcutsDialog::onChangeShortcutsClicked);

    m_closeButton = addActionButton(QString(), false, false);
    m_closeButton->setObjectName(QStringLiteral("shortcutsCloseButton"));
    connect(m_closeButton.data(), &QPushButton::clicked, this, &PDFAppShortcutsDialog::reject);

    if (tab)
    {
        PDFDeferredDeletion::connect(tab, &PDFAppTab::commandStatesChanged, this, &PDFAppShortcutsDialog::queueRefresh);
        PDFDeferredDeletion::connect(tab, &PDFAppTab::pageTitleChanged, this, &PDFAppShortcutsDialog::queueRefresh);
        if (const PDFAppContext* context = tab->getContext())
        {
            if (PDFDatabaseNotifier* notifier = context->getNotifier())
            {
                PDFDeferredDeletion::connect(notifier, &PDFDatabaseNotifier::changed, this, &PDFAppShortcutsDialog::onDatabaseChanged);
                PDFDeferredDeletion::connect(notifier, &PDFDatabaseNotifier::everythingChanged, this, &PDFAppShortcutsDialog::queueRefresh);
            }
        }
    }

    // Tab: the search, the list (its rows come after the search), the link, Close
    m_listView->setTabPredecessor(m_searchField.data());
    setTabOrder(m_searchField.data(), m_changeLink.data());
    setTabOrder(m_changeLink.data(), m_closeButton.data());

    m_list = PDFAppShortcutList::create(tab);
    retranslate();
}

PDFAppShortcutsDialog::~PDFAppShortcutsDialog() = default;

PDFAppShortcutsDialog* PDFAppShortcutsDialog::open(PDFAppTab* tab)
{
    if (!tab || PDFDeferredDeletion::isRetired(tab))
    {
        return nullptr;
    }

    QWidget* window = tab->window();
    for (PDFAppShortcutsDialog* dialog : window->findChildren<PDFAppShortcutsDialog*>(QString(), Qt::FindDirectChildrenOnly))
    {
        if (dialog->isVisible() && dialog->getTab() == tab && !PDFDeferredDeletion::isRetired(dialog))
        {
            dialog->raise();
            dialog->activateWindow();
            return dialog;
        }
    }

    PDFAppShortcutsDialog* dialog = new PDFAppShortcutsDialog(tab, window);
    PDFDeferredDeletion::setOwner(dialog, tab);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->ensurePolished();
    dialog->updateListHeight();

    // The show runs foreign code (the events of the show)
    QPointer<PDFAppShortcutsDialog> guard(dialog);
    dialog->BaseClass::open();
    return guard.data();
}

QSize PDFAppShortcutsDialog::getCardSize(const QWidget* window)
{
    if (!window)
    {
        return QSize(WIDTH, HEIGHT);
    }
    return QSize(qMin(int(WIDTH), window->width() - 2 * MARGIN_HORIZONTAL), qMin(int(HEIGHT), window->height() - 2 * MARGIN_VERTICAL));
}

QWidget* PDFAppShortcutsDialog::createSearchRow()
{
    // The field and the count of a fixed width: the field keeps its width, when the count changes
    QWidget* row = new QWidget(this);
    row->setObjectName(QStringLiteral("shortcutsSearchRow"));
    QHBoxLayout* layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(16);

    m_searchField = new PDFLineEdit(row);
    m_searchField->setObjectName(QStringLiteral("shortcutsSearch"));
    m_searchField->setSearchField();
    m_searchField->setMaxLength(MAXIMUM_SEARCH_LENGTH);
    m_searchField->setClearButtonEnabled(true);
    connect(m_searchField.data(), &QLineEdit::textChanged, this, &PDFAppShortcutsDialog::onSearchTextChanged);
    layout->addWidget(m_searchField, 1);

    m_countLabel = new PDFLabel(QString(), PDFThemeFonts::Role::Small, PDFThemeColors::TextMuted, row);
    m_countLabel->setObjectName(QStringLiteral("shortcutsCount"));
    m_countLabel->setAlignment(Qt::AlignTrailing | Qt::AlignVCenter);
    m_countLabel->setMinimumWidth(112);
    layout->addWidget(m_countLabel);
    return row;
}

QWidget* PDFAppShortcutsDialog::createEmptyState()
{
    QWidget* emptyState = new QWidget(this);
    emptyState->setObjectName(QStringLiteral("shortcutsEmpty"));
    QVBoxLayout* layout = new QVBoxLayout(emptyState);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addStretch(1);

    PDFIconBadge* icon = new PDFIconBadge(QStringLiteral("search"), 56, 24, emptyState);
    icon->setHue(PDFAccentHue::Neutral);
    layout->addWidget(icon, 0, Qt::AlignHCenter);
    layout->addSpacing(14);

    m_emptyTitle = PDFAppPageWidgets::createLabel(QString(), QFont::DemiBold, 15, PDFThemeColors::TextPrimary, emptyState);
    m_emptyTitle->setObjectName(QStringLiteral("shortcutsEmptyTitle"));
    m_emptyTitle->setTextFormat(Qt::PlainText);
    m_emptyTitle->setWordWrap(true);
    m_emptyTitle->setAlignment(Qt::AlignHCenter | Qt::AlignVCenter);
    layout->addWidget(m_emptyTitle);
    layout->addSpacing(6);

    m_emptyText = PDFAppPageWidgets::createText(QString(), PDFThemeFonts::getFont(QFont::Normal, 13), 19, PDFThemeColors::TextMuted, emptyState);
    m_emptyText->setObjectName(QStringLiteral("shortcutsEmptyText"));
    m_emptyText->setAlignment(Qt::AlignHCenter | Qt::AlignTop);
    m_emptyText->setMaximumWidth(420);
    layout->addWidget(m_emptyText, 0, Qt::AlignHCenter);
    layout->addStretch(1);
    emptyState->hide();
    return emptyState;
}

QString PDFAppShortcutsDialog::getCountText() const
{
    return m_countLabel ? m_countLabel->text() : QString();
}

void PDFAppShortcutsDialog::retranslate()
{
    setTitle(tr("Keyboard shortcuts"));
    setWindowTitle(tr("Keyboard shortcuts"));
    if (m_searchField)
    {
        m_searchField->setPlaceholderText(tr("Search actions or shortcuts…"));
        m_searchField->setAccessibleName(tr("Search actions or shortcuts"));
    }
    if (m_listView)
    {
        m_listView->setAccessibleName(tr("Keyboard shortcuts"));
        m_listView->setAccessibleDescription(tr("The arrow keys go through the shortcuts."));
    }
    if (m_legendText)
    {
        m_legendText->setText(tr("Changed by you in Settings"));
    }
    if (m_changeLink)
    {
        m_changeLink->setText(tr("Change shortcuts…"));
    }
    if (m_closeButton)
    {
        m_closeButton->setText(tr("Close"));
    }
    updateView();
}

void PDFAppShortcutsDialog::updateView()
{
    if (!m_listView || !m_searchField || !m_scrollArea)
    {
        return;
    }

    setText(m_list.title);

    const PDFAppShortcutMatcher matcher(m_searchField->text());
    const PDFAppShortcutList shownList = m_list.filtered(matcher);
    const int count = shownList.getCount();
    const int totalCount = m_list.getCount();
    QString countText;
    if (matcher.isEmpty())
    {
        countText = totalCount == 1 ? tr("%Ln shortcut", nullptr, totalCount) : tr("%Ln shortcuts", nullptr, totalCount);
    }
    else
    {
        const QString shownCount = PDFAppLocale::formatNumber(count);
        countText = totalCount == 1 ? tr("%1 of %Ln shortcut", nullptr, totalCount).arg(shownCount) : tr("%1 of %Ln shortcuts", nullptr, totalCount).arg(shownCount);
    }
    if (m_countLabel)
    {
        m_countLabel->setText(countText);
    }

    const bool isEmpty = count == 0;
    if (m_emptyTitle)
    {
        m_emptyTitle->setText(tr("No action matches “%1”.").arg(m_searchField->text().simplified()));
    }
    if (m_emptyText)
    {
        m_emptyText->setText(m_list.isTool ? tr("Only actions of the tool that have a shortcut are listed here. All commands are in Settings › Shortcuts.")
                                           : tr("Only actions of the document that have a shortcut are listed here. All commands are in Settings › Shortcuts."));
    }

    // An empty list gives its focus back to the search before it is hidden
    if (isEmpty && m_listView->isAncestorOf(focusWidget()))
    {
        m_searchField->setFocus(Qt::OtherFocusReason);
    }
    m_listView->setList(m_list, matcher, getContentWidth() - SCROLL_BAR_SPACE);
    m_scrollArea->setVisible(!isEmpty);
    if (m_emptyState)
    {
        m_emptyState->setVisible(isEmpty);
    }
    if (m_legend)
    {
        // The legend explains a dot, which is shown
        m_legend->setVisible(shownList.hasChangedShortcut());
    }
}

void PDFAppShortcutsDialog::updateListHeight()
{
    if (!m_listPlace || !layout())
    {
        return;
    }

    // The head, the search and the buttons keep their height, the list takes the rest of the card
    constexpr int MINIMUM_HEIGHT = 2 * PDFAppShortcutRow::HEIGHT;
    m_listPlace->setFixedHeight(0);
    layout()->activate();
    const QMargins shadow = getShadowMargins();
    const int chromeHeight = sizeHint().height() - shadow.top() - shadow.bottom();
    m_listPlace->setFixedHeight(qMax(MINIMUM_HEIGHT, m_cardSize.height() - chromeHeight));
    layout()->activate();
}

void PDFAppShortcutsDialog::showEvent(QShowEvent* event)
{
    BaseClass::showEvent(event);
    if (!event->spontaneous() && m_searchField)
    {
        m_searchField->setFocus(Qt::OtherFocusReason);
    }
}

void PDFAppShortcutsDialog::keyPressEvent(QKeyEvent* event)
{
    // Down leaves the search for the list
    if (event->key() == Qt::Key_Down && m_searchField && m_searchField->hasFocus() && m_listView && m_scrollArea && !m_scrollArea->isHidden())
    {
        m_listView->focusCurrentRow(Qt::OtherFocusReason);
        event->accept();
        return;
    }
    BaseClass::keyPressEvent(event);
}

void PDFAppShortcutsDialog::changeEvent(QEvent* event)
{
    BaseClass::changeEvent(event);
    if (event->type() == QEvent::LanguageChange)
    {
        // The titles of the actions are translated by the list
        m_list = PDFAppShortcutList::create(m_tab.data());
        retranslate();
    }
}

bool PDFAppShortcutsDialog::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == m_listPlace && m_listPlace && (event->type() == QEvent::Resize || event->type() == QEvent::Move || event->type() == QEvent::Show))
    {
        const QRect place = m_listPlace->geometry();
        if (m_scrollArea)
        {
            const int inset = PDFAppShortcutRow::INSET;
            m_scrollArea->setGeometry(layoutDirection() == Qt::RightToLeft ? place.adjusted(0, 0, inset, 0) : place.adjusted(-inset, 0, 0, 0));
        }
        if (m_emptyState)
        {
            m_emptyState->setGeometry(place);
        }
    }
    return BaseClass::eventFilter(watched, event);
}

void PDFAppShortcutsDialog::queueRefresh()
{
    if (!m_isRefreshQueued)
    {
        m_isRefreshQueued = true;
        QMetaObject::invokeMethod(this, &PDFAppShortcutsDialog::refresh, Qt::QueuedConnection);
    }
}

void PDFAppShortcutsDialog::refresh()
{
    m_isRefreshQueued = false;
    if (!m_tab || PDFDeferredDeletion::isRetired(m_tab.data()))
    {
        return;
    }

    PDFAppShortcutList list = PDFAppShortcutList::create(m_tab.data());
    if (list != m_list)
    {
        m_list = std::move(list);
        updateView();
    }
}

void PDFAppShortcutsDialog::onDatabaseChanged(const QString& topic)
{
    if (topic == PDFShortcutRepository::getTopic())
    {
        queueRefresh();
    }
}

void PDFAppShortcutsDialog::onSearchTextChanged()
{
    updateView();
    if (m_scrollArea)
    {
        m_scrollArea->verticalScrollBar()->setValue(0);
    }

#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    // The result of the search is read, the focus stays in the field
    if (QAccessible::isActive())
    {
        QAccessibleAnnouncementEvent announcement(this, getCountText());
        QAccessible::updateAccessibility(&announcement);
    }
#endif
}

void PDFAppShortcutsDialog::onChangeShortcutsClicked()
{
    // The dialog closes first; the navigation is the last call (it may delete the tab and its dialogs)
    const QPointer<PDFAppTab> tab = m_tab;
    accept();
    if (tab && !PDFDeferredDeletion::isRetired(tab.data()))
    {
        Q_EMIT tab->navigationRequested(PDFAppRoutes::settings(QStringLiteral("shortcuts")), PDFAppNavigationMode::Push);
    }
}

}   // namespace pdf

#include "moc_pdfappshortcutsdialog.cpp"
