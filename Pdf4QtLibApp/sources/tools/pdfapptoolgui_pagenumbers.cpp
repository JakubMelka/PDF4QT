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

#include "pdfapptoolgui_pagenumbers.h"

#include "pdfappcolorpicker.h"
#include "pdfappdocument.h"
#include "pdfappdocumentpanels_common.h"
#include "pdfappdocumenttoolbar.h"
#include "pdfappdocumentview.h"
#include "pdfapplocale.h"
#include "pdfapppagelayout.h"
#include "pdfapppagenumberoverlay.h"
#include "pdfappsettingcontrol.h"
#include "pdfapptoolgui_blank.h"
#include "pdfapptoolhost.h"
#include "pdfapptoolpagestage.h"
#include "pdfapptoolpanelbuilder.h"
#include "pdfapptoolpanelparts.h"
#include "pdfapptoolparametermodel.h"
#include "pdfapptoolresultdialog.h"
#include "pdfapptooltoolbar.h"
#include "pdfdocumenttoolguiregistry.h"

#include "pdfcatalog.h"
#include "pdfcomponentpanels.h"
#include "pdfcomponentrows.h"
#include "pdfdeferreddeletion.h"
#include "pdfdocumenttool_geometry.h"
#include "pdfdocumenttoolregistry.h"
#include "pdffluentwidgets.h"
#include "pdfpagegeometry.h"
#include "pdfstylepainter.h"
#include "pdfthememanager.h"
#include "pdfwidgetstyle.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QFontDatabase>
#include <QGridLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QJsonValue>
#include <QKeyEvent>
#include <QMetaObject>
#include <QMouseEvent>
#include <QPainter>
#include <QVBoxLayout>

#include <cmath>
#include <memory>
#include <optional>

namespace pdf
{

/// Helpers of Add Page Numbers
class PDFAppToolGUIPageNumbersHelper
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppToolGUIPageNumbersHelper)

public:
    PDFAppToolGUIPageNumbersHelper() = delete;

    using Tool = PDFDocumentToolPageNumbers;

    /// The width of the menus Style and Format (edit-page-numbers-menus-style: 280, -format: 300)
    static constexpr int STYLE_MENU_WIDTH = 280;
    static constexpr int FORMAT_MENU_WIDTH = 300;

    /// The rows of the summary are 36 apart (as the other tools, 28 + the gap 8)
    static constexpr int KEY_VALUE_ROW_GAP = 8;

    /// The field of the size of the font (edit-page-numbers: 78)
    static constexpr int SIZE_FIELD_WIDTH = 78;

    /// The property of a row of a menu with its id
    static constexpr const char* STYLE_PROPERTY = "pageNumberStyle";
    static constexpr const char* FORMAT_PROPERTY = "pageNumberFormat";
    static constexpr const char* ALIGNMENT_PROPERTY = "pageNumberAlignment";

    static QString name(const char* parameter)
    {
        return QString::fromLatin1(parameter);
    }

    /// A style of the menu Style (edit-page-numbers-menus-style): the id, the tile, the title, the description
    struct Style
    {
        const char* id;
        const char* tile;
        const char* title;
        const char* description;
        const char* shortTitle;     ///< The text of the toolbar button
    };

    static std::vector<Style> getStyles()
    {
        return {
            { Tool::STYLE_ARABIC, "1", QT_TR_NOOP("Arabic numerals"), QT_TR_NOOP("1, 2, 3, …"), QT_TR_NOOP("Arabic 1, 2, 3") },
            { Tool::STYLE_ROMAN_UPPER, "I", QT_TR_NOOP("Uppercase roman numerals"), QT_TR_NOOP("I, II, III, …"), QT_TR_NOOP("Roman I, II, III") },
            { Tool::STYLE_ROMAN_LOWER, "i", QT_TR_NOOP("Lowercase roman numerals"), QT_TR_NOOP("i, ii, iii, …"), QT_TR_NOOP("Roman i, ii, iii") },
            { Tool::STYLE_LETTERS_UPPER, "A", QT_TR_NOOP("Uppercase letters"), QT_TR_NOOP("A, B, C, …"), QT_TR_NOOP("Letters A, B, C") },
            { Tool::STYLE_LETTERS_LOWER, "a", QT_TR_NOOP("Lowercase letters"), QT_TR_NOOP("a, b, c, …"), QT_TR_NOOP("Letters a, b, c") },
        };
    }

    /// A row of the menu Format (edit-page-numbers-menus-format): the tile, the title, the text of the button
    struct Format
    {
        const char* tile;
        const char* title;
        const char* buttonTitle;
    };

    static std::vector<Format> getFormats()
    {
        return {
            { "1", QT_TR_NOOP("Number only"), QT_TR_NOOP("1") },
            { "1/N", QT_TR_NOOP("Number / total"), QT_TR_NOOP("1 / N") },
            { "P1", QT_TR_NOOP("Page number"), QT_TR_NOOP("Page 1") },
            { "P1N", QT_TR_NOOP("Page number of total"), QT_TR_NOOP("Page 1 of N") },
            { "…", QT_TR_NOOP("Custom…"), QT_TR_NOOP("Custom") },
        };
    }

    /// The translated title of a position: the title of its option of the parameter position of the core ("Bottom
    /// center"); empty for an unknown position
    static QString getPositionTitle(const QString& position)
    {
        const PDFDocumentToolParameterDefinitions definitions = Tool().getParameters();
        if (const PDFDocumentToolParameterDefinition* definition = PDFDocumentToolParameters::find(definitions, name(Tool::PARAMETER_POSITION)))
        {
            for (const PDFDocumentToolParameterOption& option : definition->getOptions())
            {
                if (option.id == position)
                {
                    return option.getTitle();
                }
            }
        }
        return QString();
    }

    /// The alignment of the column of a cell of the position (the left, the middle, the right column)
    static QString getColumnAlignment(int column)
    {
        switch (column)
        {
            case 0:
                return name(Tool::ALIGNMENT_LEFT);
            case 2:
                return name(Tool::ALIGNMENT_RIGHT);
            default:
                break;
        }
        return name(Tool::ALIGNMENT_CENTER);
    }

    /// A control of a parameter through the binder (one undo step per change), a child of \p parent
    static PDFAppSettingControl* createControl(PDFDocumentToolGUI* gui, const QString& parameter, QWidget* parent)
    {
        PDFAppToolParameterModel* model = gui ? gui->getModel() : nullptr;
        const std::optional<PDFSettingDefinition> definition = model ? model->toSettingDefinition(parameter) : std::nullopt;
        if (!definition)
        {
            return nullptr;
        }
        PDFAppSettingControl* control = new PDFAppSettingControl(gui->getContext(), *definition, parent, model->createValueStore());
        PDFDeferredDeletion::connect(model, &PDFAppToolParameterModel::changed, control, &PDFAppSettingControl::refresh);
        return control;
    }

    /// The color of a value of the model (a QColor or "#RRGGBB")
    static QColor toColor(const QVariant& value)
    {
        if (value.metaType().id() == QMetaType::QColor)
        {
            return value.value<QColor>();
        }
        const QColor color = QColor::fromString(value.toString());
        return color.isValid() ? color : QColor(0, 0, 0);
    }

    /// Points of a length in millimeters, rounded to whole points ("200 × 24 pt" of the frames)
    static qint64 toPoints(double millimeters)
    {
        return std::llround(millimeters * 72.0 / 25.4);
    }

    /// A length in millimeters rounded to 0.01 mm (the values of the model)
    static double roundMM(double millimeters)
    {
        return std::round(millimeters * 100.0) / 100.0;
    }
};

/// The values of the tool for a new version of the document: the pages follow their page objects
/// (PDFDocumentTool::mapParameters); the current selection is followed by its binder
class PDFAppPageNumbersPageFollower : public PDFAppToolValueMapper
{
public:
    PDFAppPageNumbersPageFollower(const PDFDocumentTool* tool, const PDFDocument* from, const PDFDocument* to) :
        m_tool(tool),
        m_from(from),
        m_to(to)
    {

    }

    virtual QVariantMap mapValues(const QVariantMap& values, bool isCurrent) const override
    {
        QVariantMap mapped = m_tool->mapParameters(values, m_from, m_to);
        if (isCurrent)
        {
            const QString pages = PDFAppToolGUIPageNumbersHelper::name(PDFDocumentToolPageNumbers::PARAMETER_PAGES);
            mapped.insert(pages, values.value(pages));
        }
        return mapped;
    }

private:
    const PDFDocumentTool* m_tool;
    const PDFDocument* m_from;
    const PDFDocument* m_to;
};

void PDFAppToolGUIPageNumbers::registerPageNumbersTools()
{
    const QString toolId = QString::fromLatin1(PDFDocumentToolPageNumbers::TOOL_ID);
    if (!PDFDocumentToolRegistry::isImplemented(toolId))
    {
        PDFDocumentToolRegistry::registerTool(std::make_shared<PDFDocumentToolPageNumbers>());
    }
    if (!PDFDocumentToolGUIRegistry::getFactory(toolId))
    {
        PDFDocumentToolGUIRegistry::registerFactory(toolId, std::make_shared<PDFDocumentToolGUIFactoryOf<PDFAppPageNumbersToolGUI>>());
    }
}

// ------------------------------------------------------- PDFAppPageNumberPositionGrid

PDFAppPageNumberPositionGrid::PDFAppPageNumberPositionGrid(QWidget* parent) :
    BaseClass(parent)
{
    setObjectName(QStringLiteral("pageNumberPositionGrid"));
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    setAttribute(Qt::WA_Hover, true);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    setAccessibleName(tr("Position on the page"));
    updateDescription();
    PDFDeferredDeletion::connect(PDFThemeManager::getInstance(), &PDFThemeManager::themeChanged, this, qOverload<>(&PDFAppPageNumberPositionGrid::update));
}

void PDFAppPageNumberPositionGrid::updateDescription()
{
    // A screen reader hears the cell of the keyboard and whether it is the chosen one (as PDFAnchorGrid)
    const QString position = getCellPosition(m_focusIndex);
    const QString title = PDFAppToolGUIPageNumbersHelper::getPositionTitle(position);
    setAccessibleDescription(position == m_position ? tr("%1, chosen").arg(title) : title);
}

PDFAppPageNumberPositionGrid::~PDFAppPageNumberPositionGrid() = default;

QString PDFAppPageNumberPositionGrid::getCellPosition(int index)
{
    using Tool = PDFDocumentToolPageNumbers;
    switch (index)
    {
        case 0:
            return QString::fromLatin1(Tool::POSITION_TOP_LEFT);
        case 1:
            return QString::fromLatin1(Tool::POSITION_TOP_CENTER);
        case 2:
            return QString::fromLatin1(Tool::POSITION_TOP_RIGHT);
        case 6:
            return QString::fromLatin1(Tool::POSITION_BOTTOM_LEFT);
        case 7:
            return QString::fromLatin1(Tool::POSITION_BOTTOM_CENTER);
        case 8:
            return QString::fromLatin1(Tool::POSITION_BOTTOM_RIGHT);
        default:
            break;
    }
    return QString();
}

int PDFAppPageNumberPositionGrid::getPositionCell(const QString& position)
{
    for (const int index : { 0, 1, 2, 6, 7, 8 })
    {
        if (getCellPosition(index) == position)
        {
            return index;
        }
    }
    return -1;
}

void PDFAppPageNumberPositionGrid::setPosition(const QString& position)
{
    m_position = position;
    const int index = getPositionCell(position);
    if (index != -1)
    {
        m_focusIndex = index;
    }
    updateDescription();
    update();
}

QRect PDFAppPageNumberPositionGrid::getPageRect() const
{
    const int width = 3 * CELL_SIZE + 2 * COLUMN_GAP + 2 * PAGE_PADDING;
    return QRect((this->width() - width) / 2, (height() - PAGE_HEIGHT) / 2, width, PAGE_HEIGHT);
}

QRect PDFAppPageNumberPositionGrid::getCellRect(int index) const
{
    if (index < 0 || index > 8)
    {
        return QRect();
    }

    // The top row at the top margin, the bottom row at the bottom margin, the middle row in the middle of the page
    const QRect page = getPageRect();
    const int row = index / 3;
    const int column = index % 3;
    const int rowGap = (PAGE_HEIGHT - 2 * PAGE_PADDING - 3 * CELL_SIZE) / 2;
    return QRect(page.left() + PAGE_PADDING + column * (CELL_SIZE + COLUMN_GAP), page.top() + PAGE_PADDING + row * (CELL_SIZE + rowGap), CELL_SIZE, CELL_SIZE);
}

int PDFAppPageNumberPositionGrid::getCellAt(const QPoint& position) const
{
    // Only the cells of the top and the bottom row are offered; a click into a gap belongs to the nearest cell
    for (const int index : { 0, 1, 2, 6, 7, 8 })
    {
        if (getCellRect(index).adjusted(-COLUMN_GAP / 2, -COLUMN_GAP / 2, COLUMN_GAP / 2, COLUMN_GAP / 2).contains(position))
        {
            return index;
        }
    }
    return -1;
}

QSize PDFAppPageNumberPositionGrid::sizeHint() const
{
    return QSize(3 * CELL_SIZE + 2 * COLUMN_GAP + 2 * PAGE_PADDING + 2, PAGE_HEIGHT + 2);
}

QSize PDFAppPageNumberPositionGrid::minimumSizeHint() const
{
    return sizeHint();
}

void PDFAppPageNumberPositionGrid::setHoveredIndex(int index)
{
    if (m_hoveredIndex != index)
    {
        m_hoveredIndex = index;
        update();
    }
}

void PDFAppPageNumberPositionGrid::choose(int index)
{
    const QString position = getCellPosition(index);
    if (position.isEmpty())
    {
        return;
    }

    m_focusIndex = index;
    m_position = position;
    updateDescription();
    update();

    // The last statement: a slot may close the panel and delete the grid
    Q_EMIT positionChosen(position);
}

void PDFAppPageNumberPositionGrid::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    // The page: bg/surface with border/default; the cells bg/subtle with a dot, the chosen one bg/accent with the icon
    const bool isEnabled = this->isEnabled();
    const QRectF page = QRectF(getPageRect()).adjusted(0.5, 0.5, -0.5, -0.5);
    PDFStylePainter::fill(&painter, page, PDFStylePainter::Radii(CELL_RADIUS), PDFThemeColors::BgSurface);
    PDFStylePainter::strokeInside(&painter, page, PDFStylePainter::Radii(CELL_RADIUS), PDFThemeColors::BorderDefault, 1.0);

    const int chosen = getPositionCell(m_position);
    const PDFStylePainter::Radii radii(CELL_RADIUS);
    for (int i = 0; i < 9; ++i)
    {
        const QRectF cell(getCellRect(i));
        const bool isOffered = i < 3 || i > 5;
        if (!isOffered)
        {
            PDFStylePainter::fill(&painter, cell, radii, PDFThemeColors::BgSubtle);
            continue;
        }

        const bool isChosen = i == chosen;
        if (isChosen)
        {
            PDFStylePainter::fill(&painter, cell, radii, isEnabled ? PDFThemeColors::BgAccent : PDFThemeColors::BgMuted);
            PDFStylePainter::icon(&painter, PDFStylePainter::centered(cell, QSizeF(16, 16)), QStringLiteral("hash"), isEnabled ? PDFThemeColors::IconOnAccent : PDFThemeColors::IconMuted);
        }
        else
        {
            const bool isHovered = isEnabled && i == m_hoveredIndex;
            PDFStylePainter::fill(&painter, cell, radii, isHovered ? PDFThemeColors::BgHover : PDFThemeColors::BgAccentSubtle);
            PDFStylePainter::fillEllipse(&painter, PDFStylePainter::centered(cell, QSizeF(DOT_SIZE, DOT_SIZE)),
                                         PDFStylePainter::color(isEnabled ? PDFThemeColors::BgAccent : PDFThemeColors::IconMuted));
        }

        // The focus ring of 2 px around the cell of the keyboard (after the keyboard only)
        if (i == m_focusIndex && hasFocus() && PDFWidgetStyle::isFocusRingVisible(this))
        {
            PDFStylePainter::strokeInside(&painter, cell, radii, PDFThemeColors::BorderFocus, 2.0);
        }
    }
}

void PDFAppPageNumberPositionGrid::mousePressEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton)
    {
        const int index = getCellAt(event->position().toPoint());
        if (index != -1)
        {
            event->accept();
            choose(index);
            return;
        }
    }
    BaseClass::mousePressEvent(event);
}

void PDFAppPageNumberPositionGrid::mouseMoveEvent(QMouseEvent* event)
{
    setHoveredIndex(getCellAt(event->position().toPoint()));
    BaseClass::mouseMoveEvent(event);
}

void PDFAppPageNumberPositionGrid::keyPressEvent(QKeyEvent* event)
{
    int index = -1;
    const int row = m_focusIndex / 3;
    const int column = m_focusIndex % 3;
    switch (event->key())
    {
        case Qt::Key_Space:
        case Qt::Key_Enter:
        case Qt::Key_Return:
            event->accept();
            choose(m_focusIndex);
            return;

        // The picture is never mirrored: Left goes to the left cell; Up and Down switch the top and the bottom row
        case Qt::Key_Left:
            index = column > 0 ? m_focusIndex - 1 : -1;
            break;
        case Qt::Key_Right:
            index = column < 2 ? m_focusIndex + 1 : -1;
            break;
        case Qt::Key_Up:
            index = row == 2 ? column : -1;
            break;
        case Qt::Key_Down:
            index = row == 0 ? 6 + column : -1;
            break;
        default:
            BaseClass::keyPressEvent(event);
            return;
    }

    event->accept();
    if (index != -1)
    {
        m_focusIndex = index;
        updateDescription();
        update();
    }
}

bool PDFAppPageNumberPositionGrid::event(QEvent* event)
{
    switch (event->type())
    {
        case QEvent::HoverLeave:
        case QEvent::Leave:
        case QEvent::Hide:
            setHoveredIndex(-1);
            break;

        case QEvent::FocusIn:
        case QEvent::FocusOut:
        case QEvent::EnabledChange:
            update();
            break;

        default:
            break;
    }
    return BaseClass::event(event);
}

// ------------------------------------------------------- PDFAppPageNumberPositionPanel

PDFAppPageNumberPositionPanel::PDFAppPageNumberPositionPanel(PDFDocumentToolGUI* gui, QWidget* parent) :
    BaseClass(gui && gui->getHost() ? gui->getHost()->getView() : nullptr, PANEL_WIDTH, parent)
{
    using Helper = PDFAppToolGUIPageNumbersHelper;
    using Tool = PDFDocumentToolPageNumbers;

    setObjectName(QStringLiteral("toolPanel-pageNumbersPosition"));

    // edit-page-numbers-menus-position: the caption, the grid and the column of the texts beside it
    addCaption(tr("Position on the page"));
    QWidget* content = new QWidget(this);
    QHBoxLayout* contentLayout = new QHBoxLayout(content);
    contentLayout->setContentsMargins(0, 0, 0, 0);
    contentLayout->setSpacing(12);
    m_grid = new PDFAppPageNumberPositionGrid(content);
    contentLayout->addWidget(m_grid, 0, Qt::AlignTop);

    QVBoxLayout* texts = new QVBoxLayout();
    texts->setContentsMargins(0, 0, 0, 0);
    texts->setSpacing(4);
    m_title = PDFAppPageWidgets::createLabel(QString(), QFont::Medium, 13, PDFThemeColors::TextPrimary, content);
    m_title->setObjectName(QStringLiteral("pageNumberPositionTitle"));
    texts->addWidget(m_title);
    PDFLabel* explanation = PDFAppPageWidgets::createLabel(tr("Click a cell to place the number in the margin. The middle row is not offered; Draw on the page gives a free position."),
                                                           QFont::Normal, 11, PDFThemeColors::TextTertiary, content);
    explanation->setObjectName(QStringLiteral("pageNumberPositionExplanation"));
    explanation->setWordWrap(true);
    texts->addWidget(explanation);
    texts->addSpacing(4);

    // Mirror on even pages with its sentence, Distance from the edge (the binders of the parameters)
    m_mirror = Helper::createControl(gui, Helper::name(Tool::PARAMETER_MIRROR), content);
    if (QCheckBox* checkBox = getMirrorCheckBox())
    {
        checkBox->setObjectName(QStringLiteral("pageNumberMirror"));
        checkBox->setText(tr("Mirror on even pages"));
        texts->addWidget(checkBox);
    }
    // A sentence true for every cell (the frame's "Left on even pages, right on odd pages" is false for a left cell)
    PDFLabel* mirrorText = PDFAppPageWidgets::createLabel(tr("On even pages of the document the number goes to the opposite side of the page."), QFont::Normal, 11,
                                                          PDFThemeColors::TextTertiary, content);
    mirrorText->setObjectName(QStringLiteral("pageNumberMirrorText"));
    mirrorText->setWordWrap(true);
    texts->addWidget(mirrorText);
    texts->addSpacing(4);

    QHBoxLayout* distanceRow = new QHBoxLayout();
    distanceRow->setContentsMargins(0, 0, 0, 0);
    distanceRow->setSpacing(8);
    PDFLabel* distanceLabel = PDFAppPageWidgets::createLabel(tr("Distance from the edge"), QFont::Normal, 13, PDFThemeColors::TextSecondary, content);
    distanceLabel->setWordWrap(true);
    m_distanceLabel = distanceLabel;
    distanceRow->addWidget(distanceLabel, 1);
    m_distance = Helper::createControl(gui, Helper::name(Tool::PARAMETER_DISTANCE), content);
    if (PDFDoubleSpinBox* spinBox = getDistanceSpinBox())
    {
        spinBox->setObjectName(QStringLiteral("pageNumberDistance"));
        spinBox->setSuffix(tr(" mm"));
        spinBox->setDecimals(1);
        spinBox->setFixedWidth(FIELD_WIDTH);
        spinBox->setAccessibleName(tr("Distance from the edge"));
        distanceLabel->setBuddy(spinBox);
        distanceRow->addWidget(spinBox);
    }
    texts->addLayout(distanceRow);
    contentLayout->addLayout(texts, 1);
    getContentLayout()->addWidget(content);

    // Draw on the page: two clicks on the canvas
    addDividerRow();
    m_drawRow = addRow(tr("Draw on the page"), tr("Click two corners of the number box"), QStringLiteral("crosshair"), PDFTileRow::Kind::MenuItem);
    m_drawRow->setObjectName(QStringLiteral("pageNumberDrawRow"));

    connect(m_grid.data(), &PDFAppPageNumberPositionGrid::positionChosen, this, &PDFAppPageNumberPositionPanel::onCellChosen);
    connect(m_drawRow.data(), &PDFTileRow::clicked, this, &PDFAppPageNumberPositionPanel::onDrawClicked);
}

PDFAppPageNumberPositionPanel::~PDFAppPageNumberPositionPanel() = default;

QCheckBox* PDFAppPageNumberPositionPanel::getMirrorCheckBox() const
{
    return m_mirror ? m_mirror->getCheckBox() : nullptr;
}

PDFDoubleSpinBox* PDFAppPageNumberPositionPanel::getDistanceSpinBox() const
{
    return m_distance ? m_distance->getDoubleSpinBox() : nullptr;
}

void PDFAppPageNumberPositionPanel::setPosition(const QString& position, const QString& title, bool isPlaced)
{
    // A custom box has no cell and no distance from the edges
    const bool isCustom = position == QLatin1String(PDFDocumentToolPageNumbers::POSITION_CUSTOM);
    if (m_grid)
    {
        m_grid->setPosition(isPlaced && !isCustom ? position : QString());
    }
    if (m_title)
    {
        m_title->setText(title);
    }
    if (m_distanceLabel)
    {
        m_distanceLabel->setEnabled(!isCustom);
    }
    if (PDFDoubleSpinBox* spinBox = getDistanceSpinBox())
    {
        spinBox->setEnabled(!isCustom);
    }
}

void PDFAppPageNumberPositionPanel::onCellChosen(const QString& position)
{
    // The panel closes first: a change of a parameter may start anything
    close();
    if (!PDFDeferredDeletion::isRetired(this))
    {
        Q_EMIT positionChosen(position);
    }
}

void PDFAppPageNumberPositionPanel::onDrawClicked()
{
    close();
    if (!PDFDeferredDeletion::isRetired(this))
    {
        Q_EMIT drawRequested();
    }
}

// ----------------------------------------------------------- PDFAppPageNumbersToolGUI

PDFAppPageNumbersToolGUI::PDFAppPageNumbersToolGUI(QObject* parent) :
    BaseClass(parent)
{

}

PDFAppPageNumbersToolGUI::~PDFAppPageNumbersToolGUI() = default;

QStringList PDFAppPageNumbersToolGUI::getFormatPresets()
{
    // What is written, so the menu shows the text of the document (the owner, 2026-12-14)
    return { QStringLiteral("@"), QStringLiteral("@ / #"), tr("Page @"), tr("Page @ of #") };
}

int PDFAppPageNumbersToolGUI::getFormatPresetIndex(const QString& format)
{
    return int(getFormatPresets().indexOf(format));
}

PDFDocumentPointer PDFAppPageNumbersToolGUI::getShownDocument() const
{
    const PDFAppDocument* document = getDocument();
    return document && document->isReady() ? document->getDocument() : PDFDocumentPointer();
}

const PDFPage* PDFAppPageNumbersToolGUI::getPage(PDFInteger page) const
{
    const PDFDocumentPointer document = getShownDocument();
    if (!document || page < 0 || size_t(page) >= document->getCatalog()->getPageCount())
    {
        return nullptr;
    }
    return document->getCatalog()->getPage(size_t(page));
}

PDFInteger PDFAppPageNumbersToolGUI::getPageCount() const
{
    const PDFDocumentPointer document = getShownDocument();
    return document ? PDFInteger(document->getCatalog()->getPageCount()) : 0;
}

QString PDFAppPageNumbersToolGUI::getFamily() const
{
    // An empty family is the default font of the system: the GUI writes the family a new text of Edit Content gets
    // (PDFAppEditContentTextEditor::getNewTextFamily - the font of the application)
    const PDFAppToolParameterModel* model = getModel();
    const QString family = model ? model->getValue(PDFAppToolGUIPageNumbersHelper::name(PDFDocumentToolPageNumbers::PARAMETER_FONT_FAMILY)).toString() : QString();
    return family.isEmpty() ? QGuiApplication::font().family() : family;
}

QVariantMap PDFAppPageNumbersToolGUI::getValues() const
{
    QVariantMap values = BaseClass::getRunParameters();
    values.insert(PDFAppToolGUIPageNumbersHelper::name(PDFDocumentToolPageNumbers::PARAMETER_FONT_FAMILY), getFamily());
    return values;
}

QVariantMap PDFAppPageNumbersToolGUI::getRunParameters() const
{
    return getValues();
}

std::vector<PDFInteger> PDFAppPageNumbersToolGUI::getTargetPages() const
{
    // The same pages as the core decides
    const PDFDocumentPointer document = getShownDocument();
    QString error;
    return document ? PDFDocumentToolGeometry::getPages(document.data(), getValues(), &error) : std::vector<PDFInteger>();
}

PDFDocumentToolPageNumberPlacement PDFAppPageNumbersToolGUI::getPreviewPlacement() const
{
    const PDFDocumentPointer document = getShownDocument();
    return document ? PDFDocumentToolPageNumbers::getPlacement(document.data(), getValues(), m_previewPage) : PDFDocumentToolPageNumberPlacement();
}

QString PDFAppPageNumbersToolGUI::getError(const QString& parameter) const
{
    auto it = m_errors.find(parameter);
    return it != m_errors.cend() ? it->second : QString();
}

bool PDFAppPageNumbersToolGUI::hasRangeError() const
{
    // The binder keeps a range with an error out of the model (PDFDocumentToolGUI::setInputError): the selection has it
    return m_pageSelection && m_pageSelection->getMode() == PDFPageSelection::Mode::Range && !m_pageSelection->getRangeError().isEmpty();
}

void PDFAppPageNumbersToolGUI::onPageSelectionChanged()
{
    updateAll();
}

bool PDFAppPageNumbersToolGUI::isDrawing() const
{
    return m_overlay && m_overlay->getMode() == PDFAppPageNumberOverlay::Mode::Drawing;
}

bool PDFAppPageNumbersToolGUI::isPreviewMirrored() const
{
    // Mirror on even pages: the pages with an even page number of the document (the index 1, 3, ...)
    const PDFAppToolParameterModel* model = getModel();
    const bool isMirrored = model && model->getValue(PDFAppToolGUIPageNumbersHelper::name(PDFDocumentToolPageNumbers::PARAMETER_MIRROR)).toBool();
    return isMirrored && m_previewPage >= 0 && (m_previewPage + 1) % 2 == 0;
}

QString PDFAppPageNumbersToolGUI::getOptionTitle(const char* parameter, const QString& optionId) const
{
    const PDFAppToolParameterModel* model = getModel();
    const PDFDocumentToolParameterDefinition* definition = model ? PDFDocumentToolParameters::find(model->getDefinitions(), QString::fromLatin1(parameter)) : nullptr;
    if (definition)
    {
        for (const PDFDocumentToolParameterOption& option : definition->getOptions())
        {
            if (option.id == optionId)
            {
                return option.getTitle();
            }
        }
    }
    return QString();
}

QString PDFAppPageNumbersToolGUI::getStyleTitle(const QString& styleId)
{
    for (const PDFAppToolGUIPageNumbersHelper::Style& style : PDFAppToolGUIPageNumbersHelper::getStyles())
    {
        if (styleId == QLatin1String(style.id))
        {
            return PDFAppToolGUIPageNumbersHelper::tr(style.shortTitle);
        }
    }
    return PDFAppToolGUIPageNumbersHelper::tr(PDFAppToolGUIPageNumbersHelper::getStyles().front().shortTitle);
}

QToolButton* PDFAppPageNumbersToolGUI::getStyleButton() const
{
    return m_stylePanel ? m_stylePanel->getButton() : nullptr;
}

PDFTileRow* PDFAppPageNumbersToolGUI::getStyleRow(const QString& styleId) const
{
    auto it = m_styleRows.find(styleId);
    return it != m_styleRows.cend() ? it->second.data() : nullptr;
}

QToolButton* PDFAppPageNumbersToolGUI::getFormatButton() const
{
    return m_formatPanel ? m_formatPanel->getButton() : nullptr;
}

PDFTileRow* PDFAppPageNumbersToolGUI::getFormatRow(int index) const
{
    return index >= 0 && size_t(index) < m_formatRows.size() ? m_formatRows[size_t(index)].data() : nullptr;
}

QToolButton* PDFAppPageNumbersToolGUI::getAlignmentButton(const QString& alignment) const
{
    auto it = m_alignmentButtons.find(alignment);
    return it != m_alignmentButtons.cend() ? it->second.data() : nullptr;
}

PDFSpinBox* PDFAppPageNumbersToolGUI::getFirstNumberSpinBox() const
{
    return m_firstNumber ? m_firstNumber->getSpinBox() : nullptr;
}

PDFDoubleSpinBox* PDFAppPageNumbersToolGUI::getFontSizeSpinBox() const
{
    return m_fontSize ? m_fontSize->getDoubleSpinBox() : nullptr;
}

PDFLineEdit* PDFAppPageNumbersToolGUI::getCustomFormatField() const
{
    return m_customFormat ? m_customFormat->getLineEdit() : nullptr;
}

void PDFAppPageNumbersToolGUI::describeToolbar(PDFAppToolPanelBuilder& builder)
{
    using Helper = PDFAppToolGUIPageNumbersHelper;

    // edit-page-numbers-menus-style: the five styles, the tile, the title, the sample
    m_stylePanel = builder.addMenu(QStringLiteral("pageNumbersStyle"), QStringLiteral("list-ordered"), QString(), Helper::STYLE_MENU_WIDTH);
    m_styleRows.clear();
    for (const Helper::Style& style : Helper::getStyles())
    {
        PDFTileRow* row = m_stylePanel->addRow(Helper::tr(style.title), Helper::tr(style.description), QString(), PDFTileRow::Kind::MenuItem);
        row->setObjectName(QStringLiteral("pageNumberStyle-") + QString::fromLatin1(style.id));
        row->setTileText(QString::fromUtf8(style.tile));
        row->setSelectionBehavior(PDFComponentButton::SelectionBehavior::Exclusive);
        row->setProperty(Helper::STYLE_PROPERTY, QString::fromLatin1(style.id));
        connect(row, &PDFTileRow::clicked, this, &PDFAppPageNumbersToolGUI::onStyleRowClicked);
        m_styleRows[QString::fromLatin1(style.id)] = row;
    }

    // edit-page-numbers-menus-format: the four presets (their samples are what is written) and Custom...
    m_formatPanel = builder.addMenu(QStringLiteral("pageNumbersFormat"), QStringLiteral("braces"), QString(), Helper::FORMAT_MENU_WIDTH);
    m_formatRows.clear();
    int index = 0;
    for (const Helper::Format& format : Helper::getFormats())
    {
        PDFTileRow* row = m_formatPanel->addRow(Helper::tr(format.title), QString(), QString(), PDFTileRow::Kind::MenuItem);
        row->setObjectName(QStringLiteral("pageNumberFormat-%1").arg(index));
        row->setTileText(QString::fromUtf8(format.tile));
        row->setSelectionBehavior(PDFComponentButton::SelectionBehavior::Exclusive);
        row->setProperty(Helper::FORMAT_PROPERTY, index);
        connect(row, &PDFTileRow::clicked, this, &PDFAppPageNumbersToolGUI::onFormatRowClicked);
        m_formatRows.push_back(row);
        ++index;
    }

    // edit-page-numbers-menus-position: the button and its panel
    QToolButton* positionButton = PDFAppDocumentToolbar::createToolbarMenuButton(QStringLiteral("toolMenu-page-position"), QStringLiteral("page-position"), builder.getWidget());
    builder.addWidget(positionButton);
    m_positionButton = positionButton;
    m_positionPanel = new PDFAppPageNumberPositionPanel(this, positionButton);
    if (PDFAppToolToolbar* toolbar = getToolbar())
    {
        toolbar->addPanel(positionButton, m_positionPanel);
    }
    connect(m_positionPanel.data(), &PDFAppPageNumberPositionPanel::positionChosen, this, &PDFAppPageNumbersToolGUI::onPositionChosen);
    connect(m_positionPanel.data(), &PDFAppPageNumberPositionPanel::drawRequested, this, &PDFAppPageNumbersToolGUI::onDrawRequested);

    // The three toggles of the alignment (an exclusive group, a child of the widget of the actions)
    builder.addActionDivider();
    QButtonGroup* group = new QButtonGroup(builder.getWidget());
    group->setExclusive(true);
    m_alignmentGroup = group;
    m_alignmentButtons.clear();
    const std::vector<std::pair<const char*, const char*>> alignments = { { PDFDocumentToolPageNumbers::ALIGNMENT_LEFT, "align-left" },
                                                                          { PDFDocumentToolPageNumbers::ALIGNMENT_CENTER, "text-align-center" },
                                                                          { PDFDocumentToolPageNumbers::ALIGNMENT_RIGHT, "text-align-right" } };
    for (const auto& [alignment, iconName] : alignments)
    {
        const QString id = QString::fromLatin1(alignment);
        QToolButton* button = builder.addToolButton(QStringLiteral("pageNumberAlignment-") + id, QString::fromLatin1(iconName), getOptionTitle(PDFDocumentToolPageNumbers::PARAMETER_ALIGNMENT, id), group);
        button->setProperty(Helper::ALIGNMENT_PROPERTY, id);
        m_alignmentButtons[id] = button;
    }
    connect(group, &QButtonGroup::buttonClicked, this, &PDFAppPageNumbersToolGUI::onAlignmentClicked);

    updateAll();
}

void PDFAppPageNumbersToolGUI::describeLeftPanel(PDFAppToolPanelBuilder& builder)
{
    using Helper = PDFAppToolGUIPageNumbersHelper;
    using Tool = PDFDocumentToolPageNumbers;

    // Pages to number (the shared page selection, its range error edit-page-numbers-range-error)
    m_pageSelection = builder.addPageSelection(Helper::name(Tool::PARAMETER_PAGES), tr("Pages to number"));
    m_binder = m_pageSelection ? m_pageSelection->findChild<PDFAppToolPageSelectionBinder*>() : nullptr;
    if (m_pageSelection)
    {
        // A range with an error is not written into the model (the binder): the summary and the status say it
        connect(m_pageSelection.data(), &PDFPageSelection::rangeChanged, this, &PDFAppPageNumbersToolGUI::onPageSelectionChanged);
        connect(m_pageSelection.data(), &PDFPageSelection::modeChanged, this, &PDFAppPageNumbersToolGUI::onPageSelectionChanged);
    }

    // Numbering: First number with its explanation and the error of the core
    builder.addSection(tr("Numbering"));
    PDFAppToolCard* card = new PDFAppToolCard(builder.getWidget());
    card->setObjectName(QStringLiteral("pageNumberNumberingCard"));
    card->setFieldSpacing();
    m_firstNumber = Helper::createControl(this, Helper::name(Tool::PARAMETER_FIRST_NUMBER), card);
    if (PDFSpinBox* spinBox = getFirstNumberSpinBox())
    {
        spinBox->setObjectName(QStringLiteral("pageNumberFirstNumber"));
        card->getBodyLayout()->addWidget(PDFAppToolCard::createFieldRow(tr("First number"), spinBox, card));
    }
    m_firstNumberError = PDFAppPageWidgets::createLabel(QString(), QFont::Normal, 12, PDFThemeColors::TextDanger, card);
    m_firstNumberError->setObjectName(QStringLiteral("pageNumberFirstNumberError"));
    m_firstNumberError->setWordWrap(true);
    m_firstNumberError->setVisible(false);
    card->getBodyLayout()->addWidget(m_firstNumberError);
    PDFLabel* note = PDFAppPageWidgets::createLabel(tr("Pages are numbered in their order: the first selected page gets the first number, the next one the number after it. "
                                                       "The total in the format is the page count of the whole document."),
                                                    QFont::Normal, 12, PDFThemeColors::TextTertiary, card);
    note->setObjectName(QStringLiteral("pageNumberNumberingNote"));
    note->setWordWrap(true);
    card->getBodyLayout()->addWidget(note);
    builder.addWidget(card);
    builder.endSection();

    updateAll();
}

void PDFAppPageNumbersToolGUI::describeRightPanel(PDFAppToolPanelBuilder& builder)
{
    using Helper = PDFAppToolGUIPageNumbersHelper;
    using Tool = PDFDocumentToolPageNumbers;

    // An error of the core, which no field of the panels shows (a style no font can write, a box outside of the page)
    m_errorCallout = builder.addCallout(PDFAccentHue::Red, QStringLiteral("alert-circle"), QString(), QString());
    m_errorCallout->setObjectName(QStringLiteral("pageNumberErrorCallout"));
    m_errorCallout->setVisible(false);

    // Appearance: Font with the size, Color, the custom format
    builder.addSection(tr("Appearance"));
    PDFAppToolCard* appearance = new PDFAppToolCard(builder.getWidget());
    appearance->setObjectName(QStringLiteral("pageNumberAppearanceCard"));
    appearance->setFieldSpacing();
    QWidget* fontRow = new QWidget(appearance);
    QHBoxLayout* fontLayout = new QHBoxLayout(fontRow);
    fontLayout->setContentsMargins(0, 0, 0, 0);
    fontLayout->setSpacing(PDFAppToolCard::FIELD_GAP);
    PDFLabel* fontLabel = PDFAppPageWidgets::createLabel(tr("Font"), QFont::Normal, 12, PDFThemeColors::TextSecondary, fontRow);
    fontLayout->addWidget(fontLabel);
    m_fontCombo = new PDFComboBox(fontRow);
    m_fontCombo->setObjectName(QStringLiteral("pageNumberFont"));
    m_fontCombo->setAccessibleName(tr("Font"));
    m_fontCombo->setMinimumWidth(1);
    fontLabel->setBuddy(m_fontCombo);
    fontLayout->addWidget(m_fontCombo, 1);
    m_fontSize = Helper::createControl(this, Helper::name(Tool::PARAMETER_FONT_SIZE), fontRow);
    if (PDFDoubleSpinBox* spinBox = getFontSizeSpinBox())
    {
        spinBox->setObjectName(QStringLiteral("pageNumberFontSize"));
        spinBox->setSuffix(tr(" pt"));
        spinBox->setDecimals(1);
        spinBox->setFixedWidth(Helper::SIZE_FIELD_WIDTH);
        spinBox->setAccessibleName(tr("Font size"));
        fontLayout->addWidget(spinBox);
    }
    appearance->getBodyLayout()->addWidget(fontRow);

    // A family, which the system does not have (a value stored on another computer), is said before the run
    m_fontNote = PDFAppPageWidgets::createLabel(tr("This font is not installed. A similar font is used."), QFont::Normal, 12, PDFThemeColors::TextTertiary, appearance);
    m_fontNote->setObjectName(QStringLiteral("pageNumberFontNote"));
    m_fontNote->setWordWrap(true);
    m_fontNote->setVisible(false);
    appearance->getBodyLayout()->addWidget(m_fontNote);
    connect(m_fontCombo.data(), &QComboBox::activated, this, &PDFAppPageNumbersToolGUI::onFontActivated);
    if (QGuiApplication* application = qGuiApp)
    {
        PDFDeferredDeletion::connect(application, &QGuiApplication::fontDatabaseChanged, this, &PDFAppPageNumbersToolGUI::onFontDatabaseChanged);
    }

    PDFLabel* colorLabel = PDFAppPageWidgets::createLabel(tr("Color"), QFont::Normal, 12, PDFThemeColors::TextSecondary, appearance);
    appearance->getBodyLayout()->addWidget(colorLabel);
    m_colorRow = new PDFColorSwatchRow(appearance);
    m_colorRow->setObjectName(QStringLiteral("pageNumberColors"));
    m_colorRow->setOptions(PDFColorSwatchRow::Option::Inline | PDFColorSwatchRow::Option::More);
    m_colorRow->setAccessibleName(tr("Color"));
    appearance->getBodyLayout()->addWidget(m_colorRow, 0, Qt::AlignLeading);
    connect(m_colorRow.data(), &PDFColorSwatchRow::colorSelected, this, &PDFAppPageNumbersToolGUI::onColorSelected);
    PDFAppColorPicker::attach(m_colorRow);

    // edit-page-numbers-custom-format: Custom format, its explanation and the reason of the core
    QWidget* customPart = new QWidget(appearance);
    customPart->setObjectName(QStringLiteral("pageNumberCustomFormatPart"));
    QVBoxLayout* customLayout = new QVBoxLayout(customPart);
    customLayout->setContentsMargins(0, 0, 0, 0);
    customLayout->setSpacing(6);
    PDFLabel* customLabel = PDFAppPageWidgets::createLabel(tr("Custom format"), QFont::Normal, 12, PDFThemeColors::TextSecondary, customPart);
    customLayout->addWidget(customLabel);
    m_customFormat = Helper::createControl(this, Helper::name(Tool::PARAMETER_FORMAT), customPart);
    if (PDFLineEdit* field = getCustomFormatField())
    {
        field->setObjectName(QStringLiteral("pageNumberCustomFormat"));
        field->setAccessibleName(tr("Custom format"));
        customLabel->setBuddy(field);
        customLayout->addWidget(field);
    }
    m_customFormatError = PDFAppPageWidgets::createLabel(QString(), QFont::Normal, 12, PDFThemeColors::TextDanger, customPart);
    m_customFormatError->setObjectName(QStringLiteral("pageNumberCustomFormatError"));
    m_customFormatError->setWordWrap(true);
    m_customFormatError->setVisible(false);
    customLayout->addWidget(m_customFormatError);
    PDFLabel* customHint = PDFAppPageWidgets::createLabel(tr("@ is the page number in the chosen style, # the page count of the document."), QFont::Normal, 12, PDFThemeColors::TextTertiary, customPart);
    customHint->setObjectName(QStringLiteral("pageNumberCustomFormatHint"));
    customHint->setWordWrap(true);
    customLayout->addWidget(customHint);
    appearance->getBodyLayout()->addWidget(customPart);
    m_customFormatPart = customPart;
    builder.addWidget(appearance);
    builder.endSection();

    // Preview: the text of the first numbered page and its caption
    builder.addSection(tr("Preview"));
    PDFAppToolCard* preview = new PDFAppToolCard(builder.getWidget());
    preview->setObjectName(QStringLiteral("pageNumberPreviewCard"));
    preview->setFieldSpacing();
    PDFAppToolCard* sample = new PDFAppToolCard(preview);
    m_previewText = PDFAppPageWidgets::createLabel(QString(), QFont::Normal, 15, PDFThemeColors::TextPrimary, sample);
    m_previewText->setObjectName(QStringLiteral("pageNumberPreviewText"));
    m_previewText->setAlignment(Qt::AlignCenter);
    m_previewText->setMinimumWidth(1);
    m_previewText->setMinimumHeight(30);
    sample->getBodyLayout()->addWidget(m_previewText);
    preview->getBodyLayout()->addWidget(sample);
    m_previewCaption = PDFAppPageWidgets::createLabel(QString(), QFont::Normal, 12, PDFThemeColors::TextTertiary, preview);
    m_previewCaption->setObjectName(QStringLiteral("pageNumberPreviewCaption"));
    m_previewCaption->setWordWrap(true);
    preview->getBodyLayout()->addWidget(m_previewCaption);
    builder.addWidget(preview);
    builder.endSection();

    // Summary: Pages, Numbers, Position, Box and the sentence below them
    builder.addSection(tr("Summary"));
    m_summary = builder.addKeyValues();
    m_summary->setObjectName(QStringLiteral("pageNumberSummary"));
    m_summary->setRowGap(Helper::KEY_VALUE_ROW_GAP);
    if (PDFAppToolCard* summaryCard = qobject_cast<PDFAppToolCard*>(m_summary->parentWidget()))
    {
        PDFLabel* summaryNote = PDFAppPageWidgets::createLabel(tr("The numbers are written into the page content, on top of the existing content. Pages of another size keep the same distance from the nearest corner."),
                                                               QFont::Normal, 12, PDFThemeColors::TextTertiary, summaryCard);
        summaryNote->setObjectName(QStringLiteral("pageNumberSummaryNote"));
        summaryNote->setWordWrap(true);
        summaryCard->getBodyLayout()->addWidget(summaryNote);
    }
    builder.endSection();

    m_isFamiliesStale = true;
    updateAll();
}

QWidget* PDFAppPageNumbersToolGUI::createCanvasPage(QWidget* parent)
{
    const PDFAppToolHost* host = getHost();
    m_canvas = new PDFAppToolPageCanvas(1, parent);
    PDFAppToolPageStage* stage = m_canvas->getStage(0);
    stage->setProxy(host && host->getView() ? host->getView()->getProxy() : nullptr);

    // edit-page-numbers-empty: the callout above the page while nothing is placed (in the place of the title of the stage)
    m_emptyCallout = new PDFAppToolCallout(PDFAccentHue::Blue, QStringLiteral("info"), tr("Place the number box"),
                                           tr("Pick a position in the toolbar, or choose Draw on the page and click two corners of the box. The box is repeated on every selected page."), stage);
    m_emptyCallout->setObjectName(QStringLiteral("pageNumberEmptyCallout"));
    stage->setTexts(m_emptyCallout, { m_canvas->getCaptionLabel(0) }, PDFAppToolPageCanvas::SINGLE_TEXT_GAP);

    m_overlay = new PDFAppPageNumberOverlay(stage);
    connect(m_overlay.data(), &PDFAppPageNumberOverlay::rectChanged, this, &PDFAppPageNumbersToolGUI::onOverlayRectChanged);
    connect(m_overlay.data(), &PDFAppPageNumberOverlay::rectChosen, this, &PDFAppPageNumbersToolGUI::onOverlayRectChosen);
    connect(m_overlay.data(), &PDFAppPageNumberOverlay::drawingChanged, this, &PDFAppPageNumbersToolGUI::onOverlayDrawingChanged);
    connect(m_overlay.data(), &PDFAppPageNumberOverlay::dragFinished, this, &PDFAppPageNumbersToolGUI::onOverlayDragFinished);

    if (PDFDocumentToolShell* shell = getShell(); shell && !m_isShellConnected)
    {
        m_isShellConnected = true;
        PDFDeferredDeletion::connect(shell, &PDFDocumentToolShell::stateChanged, this, &PDFAppPageNumbersToolGUI::onShellStateChanged);
    }

    updateAll();
    if (!PDFDeferredDeletion::isRetired(this))
    {
        showPreviewPageInView();
    }
    return m_canvas.data();
}

void PDFAppPageNumbersToolGUI::onShellStateChanged(PDFDocumentToolShell::State state)
{
    // Nothing of the tool below the result dialog
    m_isDeciding = state == PDFDocumentToolShell::State::Deciding;
    updateTool();
}

void PDFAppPageNumbersToolGUI::onRunStateChanged(bool isRunning)
{
    m_isRunning = isRunning;
    BaseClass::onRunStateChanged(isRunning);
    if (!PDFDeferredDeletion::isRetired(this))
    {
        updateTool();
    }
}

void PDFAppPageNumbersToolGUI::translateDefaultFormat()
{
    // The default format of the core is English ("Page @ of #", the MCP schema keeps it); the GUI starts with its own
    // translated preset, so a translated interface shows the preset, not Custom, and writes its text. A value, which
    // follows no choice of the user: no undo step (setFollowingValue); the parts follow by the change of the model.
    PDFAppToolParameterModel* model = getModel();
    if (m_isDefaultFormatChecked || !model)
    {
        return;
    }
    m_isDefaultFormatChecked = true;

    // Known limit: the value is compared with the English default, so a stored last format "Page @ of #" (chosen in an
    // English session or typed) is translated too, at the next opening in a translated interface. The parameter model
    // starts with the stored values merged into the defaults and does not say which value it restored, nor does the
    // repository (getValues gives the defaults of the values, which are not stored) - telling them apart needs a change
    // of the model outside of this tool. No translation of the texts exists yet.
    const QString name = PDFAppToolGUIPageNumbersHelper::name(PDFDocumentToolPageNumbers::PARAMETER_FORMAT);

    // The preset "Page number of total" is the translated default format
    const QString translated = getFormatPresets().value(FORMAT_PRESET_COUNT - 1);
    if (model->getValue(name).toString() == QLatin1String(PDFDocumentToolPageNumbers::DEFAULT_FORMAT) && translated != QLatin1String(PDFDocumentToolPageNumbers::DEFAULT_FORMAT))
    {
        model->setFollowingValue(name, translated);
    }
}

void PDFAppPageNumbersToolGUI::updateAll()
{
    // The first time: the translated default format (a change of the model, whose slots run this again)
    translateDefaultFormat();
    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // The validation of the core with the values of now (the errors of the fields, the Primary button)
    m_errors.clear();
    const PDFDocumentPointer document = getShownDocument();
    const PDFDocumentToolShell* shell = getShell();
    if (document && shell && shell->getTool())
    {
        PDFDocumentToolInputDocument input;
        input.document = document;
        const PDFDocumentToolContext context = PDFDocumentToolContext::create(std::move(input));
        for (const PDFDocumentToolParameterError& error : shell->getTool()->validate(context, getValues()))
        {
            m_errors.emplace(error.parameter, error.message);
        }
    }

    updateTool();

    // The slots of the state of the Primary button may retire this GUI: the status is said only by a GUI, which is not
    // retired, the last thing
    updateConfirmState();
    if (!PDFDeferredDeletion::isRetired(this))
    {
        updateStatusText();
    }
}

void PDFAppPageNumbersToolGUI::updateTool()
{
    // The page of the preview: the first selected page (a selection without a page keeps the page of before)
    const std::vector<PDFInteger> targets = getTargetPages();
    const PDFInteger pageCount = getPageCount();
    if (!targets.empty())
    {
        m_previewPage = targets.front();
    }
    m_previewPage = pageCount > 0 ? qBound(PDFInteger(0), m_previewPage, pageCount - 1) : -1;

    const PDFDocumentToolPageNumberSettings settings = PDFDocumentToolPageNumbers::getSettings(getValues());
    const PDFDocumentToolPageNumberPlacement placement = getPreviewPlacement();
    updateToolbar(settings);
    updateRightPanel(settings, placement, targets);
    updateCanvas(settings, placement);
}

void PDFAppPageNumbersToolGUI::updateToolbar(const PDFDocumentToolPageNumberSettings& settings)
{
    using Helper = PDFAppToolGUIPageNumbersHelper;

    const bool isEnabled = !m_isDeciding && !m_isRunning;
    const QString styleId = PDFDocumentToolPageNumbers::getStyleId(settings.style);
    if (QToolButton* button = getStyleButton())
    {
        const QString text = getStyleTitle(styleId);
        button->setText(text);
        button->setToolTip(text);
        button->setEnabled(isEnabled);
    }
    for (const auto& [rowId, row] : m_styleRows)
    {
        if (row)
        {
            const QSignalBlocker blocker(row);
            row->setChecked(rowId == styleId);
        }
    }

    // The samples of the presets are what is written for the first number (no thousands separator, decision 2)
    const int presetIndex = getFormatPresetIndex(settings.format);
    const QStringList presets = getFormatPresets();
    const std::vector<Helper::Format> formats = Helper::getFormats();
    const PDFInteger total = getPageCount();
    for (size_t i = 0; i < m_formatRows.size(); ++i)
    {
        PDFTileRow* row = m_formatRows[i];
        if (!row)
        {
            continue;
        }
        const QSignalBlocker blocker(row);
        row->setChecked(int(i) == presetIndex || (int(i) == FORMAT_CUSTOM_INDEX && presetIndex == -1));
        if (int(i) < FORMAT_PRESET_COUNT)
        {
            row->setDescription(PDFDocumentToolPageNumbers::formatNumber(presets[int(i)], settings.style, settings.firstNumber, total));
        }
        else
        {
            row->setDescription(tr("Your own text with @ and #"));
        }
    }
    if (QToolButton* button = getFormatButton())
    {
        const QString text = Helper::tr(formats[size_t(presetIndex >= 0 ? presetIndex : FORMAT_CUSTOM_INDEX)].buttonTitle);
        button->setText(text);
        button->setToolTip(text);
        button->setEnabled(isEnabled);
    }

    // The position: "Position…" while nothing is placed, Draw on the page during a drawing, else the title of the position
    const QString positionTitle = getOptionTitle(PDFDocumentToolPageNumbers::PARAMETER_POSITION, settings.position);
    if (m_positionButton)
    {
        QString text = positionTitle;
        if (isDrawing())
        {
            text = tr("Draw on the page");
        }
        else if (!m_isPlaced)
        {
            text = tr("Position…");
        }
        m_positionButton->setText(text);
        m_positionButton->setToolTip(text);
        m_positionButton->setEnabled(isEnabled);
    }
    if (m_positionPanel)
    {
        m_positionPanel->setPosition(settings.position, m_isPlaced ? positionTitle : tr("Not placed yet"), m_isPlaced);
    }

    const QString alignmentId = getValues().value(Helper::name(PDFDocumentToolPageNumbers::PARAMETER_ALIGNMENT)).toString();
    for (const auto& [id, button] : m_alignmentButtons)
    {
        if (button)
        {
            const QSignalBlocker blocker(button);
            button->setChecked(id == alignmentId);
            button->setEnabled(isEnabled);
        }
    }
}

QString PDFAppPageNumbersToolGUI::getPreviewText(const PDFDocumentToolPageNumberSettings& settings, const PDFDocumentToolPageNumberPlacement& placement) const
{
    if (placement.isValid)
    {
        return placement.text;
    }
    if (PDFDocumentToolPageNumbers::checkFormat(settings.format).isEmpty())
    {
        return PDFDocumentToolPageNumbers::formatNumber(settings.format, settings.style, settings.firstNumber, getPageCount());
    }
    return QStringLiteral("–");
}

QString PDFAppPageNumbersToolGUI::getNumbersText(const PDFDocumentToolPageNumberSettings& settings, PDFInteger count) const
{
    // "1 – 1,592": arabic numbers are counts of the panel (PDFAppLocale), the other styles are written as in the document
    if (count <= 0 || !PDFDocumentToolPageNumbers::checkNumbers(settings.style, settings.firstNumber, count).isEmpty())
    {
        return QStringLiteral("–");
    }

    const PDFInteger first = settings.firstNumber;
    const PDFInteger last = settings.firstNumber + count - 1;
    const bool isArabic = settings.style == PDFPageLabel::NumberingStyle::DecimalArabic;
    const QString firstText = isArabic ? PDFAppLocale::formatNumber(first) : PDFDocumentToolPageNumbers::formatNumber(QStringLiteral("@"), settings.style, first, 0);
    if (count == 1)
    {
        return firstText;
    }
    const QString lastText = isArabic ? PDFAppLocale::formatNumber(last) : PDFDocumentToolPageNumbers::formatNumber(QStringLiteral("@"), settings.style, last, 0);
    return tr("%1 – %2").arg(firstText, lastText);
}

void PDFAppPageNumbersToolGUI::updateFamilies()
{
    if (!m_fontCombo)
    {
        return;
    }

    // The families of the system (decision 1: no fonts of the document), filled once and again when the fonts of the
    // application change - as the card Text of Edit Content
    if (m_isFamiliesStale || m_fontCombo->count() == 0)
    {
        m_isFamiliesStale = false;
        m_families = QFontDatabase::families();
        const QSignalBlocker blocker(m_fontCombo);
        m_fontCombo->clear();
        for (const QString& family : m_families)
        {
            m_fontCombo->addItem(family, family);
        }
    }

    // A family, which the system does not have (a stored value), is shown as the first item, with the note under the field
    const QString family = getFamily();
    int index = m_fontCombo->findData(family);
    const QSignalBlocker blocker(m_fontCombo);
    if (index == -1)
    {
        m_fontCombo->insertItem(0, family, family);
        index = 0;
    }
    m_fontCombo->setCurrentIndex(index);
    if (m_fontNote)
    {
        m_fontNote->setVisible(!QFontDatabase::hasFamily(family));
    }
}

void PDFAppPageNumbersToolGUI::updateRightPanel(const PDFDocumentToolPageNumberSettings& settings, const PDFDocumentToolPageNumberPlacement& placement, const std::vector<PDFInteger>& targets)
{
    using Helper = PDFAppToolGUIPageNumbersHelper;
    using Tool = PDFDocumentToolPageNumbers;

    // First number: the reason of the core under the field (a last number above 3999 / 2600)
    const QString numbersError = getError(Helper::name(Tool::PARAMETER_FIRST_NUMBER));
    if (m_firstNumberError)
    {
        m_firstNumberError->setText(numbersError);
        m_firstNumberError->setVisible(!numbersError.isEmpty());
    }

    // The error callout: a character of the style without a font, a custom box outside of the page
    if (m_errorCallout)
    {
        const QString styleError = getError(Helper::name(Tool::PARAMETER_STYLE));
        const QString boxError = getError(Helper::name(Tool::PARAMETER_WIDTH));
        if (!styleError.isEmpty())
        {
            m_errorCallout->setTexts(tr("The style cannot be written"), styleError);
        }
        else if (!boxError.isEmpty())
        {
            m_errorCallout->setTexts(tr("The number box reaches outside the page"), boxError);
        }
        m_errorCallout->setVisible(!styleError.isEmpty() || !boxError.isEmpty());
    }

    updateFamilies();
    if (m_colorRow)
    {
        m_colorRow->setColor(settings.color);
    }

    // Custom format: shown by Custom…, by a format of no preset and by an error of the format
    const QString formatError = getError(Helper::name(Tool::PARAMETER_FORMAT));
    if (m_customFormatPart)
    {
        m_customFormatPart->setVisible(m_isCustomFormatShown || getFormatPresetIndex(settings.format) == -1 || !formatError.isEmpty());
    }
    if (m_customFormatError)
    {
        m_customFormatError->setText(formatError);
        m_customFormatError->setVisible(!formatError.isEmpty());
    }

    // Preview: "Page 1 of 1592" and "First numbered page · Inter 12 pt · Arabic 1, 2, 3"
    if (m_previewText)
    {
        m_previewText->setText(getPreviewText(settings, placement));
    }
    if (m_previewCaption)
    {
        m_previewCaption->setText(tr("First numbered page · %1 %2 pt · %3").arg(getFamily(), PDFAppBlankToolGUI::formatMillimeters(settings.fontSize),
                                                                                    getStyleTitle(Tool::getStyleId(settings.style))));
    }

    // Summary: Pages, Numbers, Position, Box
    if (m_summary)
    {
        // The pages by the value of the parameter: a range of no page is invalid (edit-page-numbers-range-error), the
        // whole document without a filter is "All"
        const int count = int(targets.size());
        QString selectionError;
        const std::optional<PDFDocumentToolPageSelection> selection = PDFDocumentToolPageSelection::fromVariant(getValues().value(Helper::name(Tool::PARAMETER_PAGES)), &selectionError);
        const bool isAll = selection && selection->pages.isEmpty() && selection->filters == PDFDocumentToolPageSelection::Filters() && !selection->isNone;
        QString pages;
        if (hasRangeError())
        {
            pages = tr("Invalid range");
        }
        else if (!getError(Helper::name(Tool::PARAMETER_PAGES)).isEmpty() || count == 0)
        {
            pages = !selection || !selection->pages.isEmpty() ? tr("Invalid range") : tr("No page selected");
        }
        else if (isAll && count > 1)
        {
            pages = tr("All %Ln pages", nullptr, count);
        }
        else
        {
            pages = PDFDocumentToolFormat::formatPageCount(count);
        }

        QString position = tr("Not placed yet");
        QString box = QStringLiteral("–");
        if (m_isPlaced)
        {
            position = getOptionTitle(Tool::PARAMETER_POSITION, settings.position);
            box = tr("%1 × %2 pt").arg(PDFAppLocale::formatNumber(Helper::toPoints(settings.boxMM.width())), PDFAppLocale::formatNumber(Helper::toPoints(settings.boxMM.height())));
        }

        m_summary->clear();
        m_summary->addRow(tr("Pages"), pages);
        m_summary->addRow(tr("Numbers"), hasRangeError() ? QStringLiteral("–") : getNumbersText(settings, count));
        m_summary->addRow(tr("Position"), position);
        m_summary->addRow(tr("Box"), box);
    }
}

void PDFAppPageNumbersToolGUI::updateCanvas(const PDFDocumentToolPageNumberSettings& settings, const PDFDocumentToolPageNumberPlacement& placement)
{
    PDFAppToolPageStage* stage = m_canvas ? m_canvas->getStage(0) : nullptr;
    if (!stage)
    {
        return;
    }

    const PDFAppDocument* appDocument = getDocument();
    const PDFDocumentPointer document = getShownDocument();
    m_canvas->setTitle(tr("%1 · number preview").arg(PDFAppPanelWidgets::getPageTitle(document ? document->getCatalog() : nullptr, m_previewPage)));
    stage->setShownBox(PDFPageGeometry::Box::CropBox);
    stage->setPage(document, appDocument ? appDocument->getId() : QString(), m_previewPage);

    const PDFPage* page = getPage(m_previewPage);
    QString caption;
    bool isCaptionError = false;
    if (m_overlay && page)
    {
        // The space of the stage is the visible page in units; the core gives millimeters of the same page
        const qreal factor = page->getMillimetersToUnits();
        m_overlay->setBounds(QRectF(QPointF(0.0, 0.0), stage->getPageSize()));
        m_overlay->setMinimumSize(PDFDocumentToolPageNumbers::MINIMUM_BOX_SIDE_MM * factor);
        m_overlay->setInactive(m_isDeciding || m_isRunning);
        m_overlay->setNumber(placement.isValid ? placement.text : QString(), getFamily(), placement.isValid ? placement.fontSize : settings.fontSize,
                             settings.color, placement.isValid ? placement.line.horizontalAnchor : settings.alignment);

        // The middle of the line by the cap height of the run (getPlacement), so the preview and the written number agree
        m_overlay->setCapHeight(placement.isValid ? placement.line.capHeight : 0.0);

        if (isDrawing())
        {
            caption = m_overlay->getFirstCorner() ? tr("Click the opposite corner of the box") : tr("Click the first corner of the box");
        }
        else if (!m_isPlaced)
        {
            m_overlay->setEmpty();
        }
        else
        {
            if (placement.isValid)
            {
                const QRectF box = placement.boxMM;
                m_overlay->setPlaced(QRectF(box.left() * factor, box.top() * factor, box.width() * factor, box.height() * factor));
                caption = tr("%1 · drag the box or its corners").arg(placement.text);
            }
            else if (m_overlay->getMode() != PDFAppPageNumberOverlay::Mode::Placed)
            {
                m_overlay->setPlaced(m_overlay->getRect());
            }

            const QString boxError = getError(PDFAppToolGUIPageNumbersHelper::name(PDFDocumentToolPageNumbers::PARAMETER_WIDTH));
            if (!boxError.isEmpty())
            {
                caption = boxError;
                isCaptionError = true;
            }
        }
    }

    if (m_emptyCallout)
    {
        const bool isVisible = !m_isPlaced && !isDrawing();
        if (m_emptyCallout->isVisibleTo(stage) != isVisible)
        {
            m_emptyCallout->setVisible(isVisible);
            stage->updateTextGeometry();
        }
    }
    m_canvas->setCaption(0, caption, isCaptionError);
}

void PDFAppPageNumbersToolGUI::showPreviewPageInView()
{
    // The view is hidden by the canvas during the mode: its current page is the page item of the status bar (as Crop,
    // K48); leaving the mode restores the page of the entry. A foreign call: the last one
    const PDFAppToolHost* host = getHost();
    PDFAppDocumentView* view = host ? host->getView() : nullptr;
    if (view && m_previewPage >= 0 && view->getCurrentPageIndex() != m_previewPage)
    {
        view->goToPage(m_previewPage);
    }
}

bool PDFAppPageNumbersToolGUI::isConfirmEnabled() const
{
    return BaseClass::isConfirmEnabled() && m_isPlaced && !isDrawing() && m_errors.empty() && !getTargetPages().empty();
}

QString PDFAppPageNumbersToolGUI::getConfirmRefusalReason() const
{
    if (isDrawing())
    {
        return tr("End the drawing first");
    }
    if (!m_isPlaced)
    {
        return tr("Choose a position first");
    }
    if (hasRangeError() || getTargetPages().empty())
    {
        return tr("Choose a page first");
    }
    return m_errors.empty() ? BaseClass::getConfirmRefusalReason() : tr("Check the values");
}

std::vector<PDFAppToolKeyGroup> PDFAppPageNumbersToolGUI::getKeyGroups() const
{
    using Mode = PDFAppPageNumberOverlay::Mode;

    PDFAppToolKeyGroup toolGroup = PDFAppToolKeyGroup::createToolGroup();
    PDFAppToolKeyGroup boxGroup = PDFAppPageNumberOverlay::getKeyGroup(Mode::Placed);
    PDFAppToolKeyGroup drawGroup = PDFAppPageNumberOverlay::getKeyGroup(Mode::Drawing);
    if (m_isRunning || m_isDeciding)
    {
        boxGroup.setUnavailable(PDFAppCommandReasons::operationRunning());
        drawGroup.setUnavailable(PDFAppCommandReasons::operationRunning());
    }
    else if (isDrawing())
    {
        // Esc: the first corner is a drag, which the shell cancels, then handleEscape; else the shell closes the tool
        toolGroup.add(m_overlay->isToolDragActive() ? tr("Forget the first corner") : tr("End the drawing"), QKeySequence(Qt::Key_Escape));
        boxGroup.setUnavailable(tr("End the drawing first"));
    }
    else
    {
        if (!m_isPlaced)
        {
            boxGroup.setUnavailable(tr("Choose a position first"));
        }
        drawGroup.setUnavailable(tr("Click Draw on the page first"));
    }
    return { std::move(toolGroup), std::move(boxGroup), std::move(drawGroup) };
}

void PDFAppPageNumbersToolGUI::onParametersChanged(const QString& name)
{
    BaseClass::onParametersChanged(name);
    const PDFInteger previewPage = m_previewPage;
    updateAll();
    if (!PDFDeferredDeletion::isRetired(this) && previewPage != m_previewPage)
    {
        showPreviewPageInView();
    }
}

void PDFAppPageNumbersToolGUI::followPages()
{
    const PDFDocumentPointer document = getShownDocument();
    const PDFDocumentPointer previousDocument = m_pageDocument;
    if (!document || document == previousDocument)
    {
        return;
    }

    // The state first: a slot of the model, which runs this again, finds the new version
    m_pageDocument = document;
    const PDFDocumentToolShell* shell = getShell();
    if (!previousDocument || !shell || !shell->getTool() || !getModel())
    {
        return;
    }

    const std::shared_ptr<const PDFDocumentTool> tool = shell->getTool();
    const std::vector<PDFInteger> pageMap = PDFDocumentToolPageSelection::mapPageIndices(previousDocument.data(), document.data());
    if (m_binder)
    {
        m_binder->followPages(previousDocument.data(), pageMap);
        if (PDFDeferredDeletion::isRetired(this))
        {
            return;
        }
    }
    if (PDFAppToolParameterModel* model = getModel())
    {
        model->mapValues(PDFAppPageNumbersPageFollower(tool.get(), previousDocument.data(), document.data()));
    }
}

void PDFAppPageNumbersToolGUI::onDocumentChanged()
{
    if (!m_pageDocument)
    {
        m_pageDocument = getShownDocument();
    }

    // An assistant may change the pages below an open tool: the values follow their pages
    followPages();
    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }
    updateAll();
}

QString PDFAppPageNumbersToolGUI::getConfirmText() const
{
    // edit-page-numbers: "Add Page Numbers"
    return tr("Add Page Numbers");
}

QString PDFAppPageNumbersToolGUI::getStatusText() const
{
    using Helper = PDFAppToolGUIPageNumbersHelper;
    using Tool = PDFDocumentToolPageNumbers;

    if (m_isDeciding || m_isRunning || !getShownDocument())
    {
        return BaseClass::getStatusText();
    }

    // The texts of the frames (edit-page-numbers-range-error, -drawing, -custom-format, -empty, edit-page-numbers)
    if (hasRangeError() || !getError(Helper::name(Tool::PARAMETER_PAGES)).isEmpty() || getTargetPages().empty())
    {
        return tr("Fix the page range to continue");
    }
    if (isDrawing())
    {
        if (m_overlay && m_overlay->getFirstCorner() && m_overlay->isCornerTooClose())
        {
            return tr("Number box: the corners are too close · click the opposite corner farther away · right-click starts over");
        }
        return m_overlay && m_overlay->getFirstCorner() ? tr("Number box: click the opposite corner · right-click starts over · C shows the large cross")
                                                         : tr("Number box: click the first corner · C shows the large cross");
    }
    if (m_customFormatPart && m_customFormatPart->isVisibleTo(m_customFormatPart->parentWidget()))
    {
        return tr("Custom format: @ is the number, # the page count");
    }
    if (!m_isPlaced)
    {
        return tr("Choose a position for the page numbers");
    }
    return tr("Drag the box to move it, drag a corner to resize · the preview shows the first selected page");
}

void PDFAppPageNumbersToolGUI::fillResultInput(PDFAppToolResultInput* input) const
{
    BaseClass::fillResultInput(input);

    // edit-page-numbers-done: "Page numbers added to 1,592 pages", "Nothing has been written yet – choose what to do with
    // the result."
    const int count = input->result.data.value(QStringLiteral("numberedCount")).toInt();
    if (count > 0)
    {
        input->title = tr("Page numbers added to %1").arg(PDFDocumentToolFormat::formatPageCount(count));
    }
    input->subtitle = tr("Nothing has been written yet – choose what to do with the result.");
    if (m_canvas)
    {
        input->scrimTarget = m_canvas.data();
    }
}

bool PDFAppPageNumbersToolGUI::handleEscape()
{
    // Esc ends Draw on the page (a drawing with its first corner is a drag, which the shell cancels before)
    if (!isDrawing())
    {
        return false;
    }
    m_overlay->stopDrawing();
    updateAll();
    return true;
}

QString PDFAppPageNumbersToolGUI::getEscapeModeName() const
{
    return isDrawing() ? tr("Draw on the page") : QString();
}

void PDFAppPageNumbersToolGUI::chooseStyle(const QString& styleId)
{
    // The panel closes first: a change of a parameter may start anything
    if (m_stylePanel)
    {
        m_stylePanel->close();
    }
    if (!PDFDeferredDeletion::isRetired(this) && getModel())
    {
        // The model announces the change (the last call)
        getModel()->setValue(PDFAppToolGUIPageNumbersHelper::name(PDFDocumentToolPageNumbers::PARAMETER_STYLE), styleId);
    }
}

void PDFAppPageNumbersToolGUI::chooseFormatPreset(int index)
{
    if (m_formatPanel)
    {
        m_formatPanel->close();
    }
    if (PDFDeferredDeletion::isRetired(this) || !getModel())
    {
        return;
    }

    if (index == FORMAT_CUSTOM_INDEX)
    {
        // Custom…: the field of the format in the card Appearance takes the focus (edit-page-numbers-custom-format)
        m_isCustomFormatShown = true;
        updateAll();
        if (!PDFDeferredDeletion::isRetired(this))
        {
            if (PDFLineEdit* field = getCustomFormatField())
            {
                field->setFocus(Qt::OtherFocusReason);
            }
        }
        return;
    }

    const QStringList presets = getFormatPresets();
    if (index >= 0 && index < presets.size())
    {
        m_isCustomFormatShown = false;

        // The model announces the change (the last call); the same format announces nothing, the parts follow
        const QString name = PDFAppToolGUIPageNumbersHelper::name(PDFDocumentToolPageNumbers::PARAMETER_FORMAT);
        if (getModel()->getValue(name).toString() == presets[index])
        {
            updateAll();
            return;
        }
        getModel()->setValue(name, presets[index]);
    }
}

void PDFAppPageNumbersToolGUI::choosePosition(const QString& position)
{
    using Helper = PDFAppToolGUIPageNumbersHelper;
    using Tool = PDFDocumentToolPageNumbers;

    const int cell = PDFAppPageNumberPositionGrid::getPositionCell(position);
    PDFAppToolParameterModel* model = getModel();
    if (cell == -1 || !model || m_isDeciding || m_isRunning)
    {
        return;
    }

    // A cell places the box in the margin and sets the alignment of its column (one undo step); the user may change the
    // alignment afterwards
    const bool wasDrawing = isDrawing();
    if (wasDrawing)
    {
        m_overlay->stopDrawing();
    }
    const bool wasPlaced = m_isPlaced;
    m_isPlaced = true;
    QVariantMap values;
    values.insert(Helper::name(Tool::PARAMETER_POSITION), position);
    values.insert(Helper::name(Tool::PARAMETER_ALIGNMENT), Helper::getColumnAlignment(cell % 3));
    QVariantMap current = model->getValues();
    bool isChanged = false;
    for (auto it = values.cbegin(); it != values.cend(); ++it)
    {
        isChanged = isChanged || current.value(it.key()) != it.value();
    }
    if (!isChanged)
    {
        // The values are those of the cell already (the first placing, or the same cell during a drawing, which has just
        // ended): the parts follow the new state
        if (!wasPlaced || wasDrawing)
        {
            updateAll();
        }
        return;
    }

    // The model announces the change (the last call)
    model->setValues(values);
}

void PDFAppPageNumbersToolGUI::chooseAlignment(const QString& alignment)
{
    PDFAppToolParameterModel* model = getModel();
    if (model && !m_isDeciding && !m_isRunning)
    {
        // The model announces the change (the last call)
        model->setValue(PDFAppToolGUIPageNumbersHelper::name(PDFDocumentToolPageNumbers::PARAMETER_ALIGNMENT), alignment);
    }
}

void PDFAppPageNumbersToolGUI::startDrawing()
{
    if (!m_overlay || m_isDeciding || m_isRunning)
    {
        return;
    }

    // edit-page-numbers-drawing: two clicks on the page
    m_overlay->startDrawing();
    updateAll();
}

void PDFAppPageNumbersToolGUI::onStyleRowClicked()
{
    if (QObject* row = sender())
    {
        chooseStyle(row->property(PDFAppToolGUIPageNumbersHelper::STYLE_PROPERTY).toString());
    }
}

void PDFAppPageNumbersToolGUI::onFormatRowClicked()
{
    if (QObject* row = sender())
    {
        chooseFormatPreset(row->property(PDFAppToolGUIPageNumbersHelper::FORMAT_PROPERTY).toInt());
    }
}

void PDFAppPageNumbersToolGUI::onAlignmentClicked(QAbstractButton* button)
{
    if (button)
    {
        chooseAlignment(button->property(PDFAppToolGUIPageNumbersHelper::ALIGNMENT_PROPERTY).toString());
    }
}

void PDFAppPageNumbersToolGUI::onPositionChosen(const QString& position)
{
    choosePosition(position);
}

void PDFAppPageNumbersToolGUI::onDrawRequested()
{
    startDrawing();
}

void PDFAppPageNumbersToolGUI::onFontActivated(int index)
{
    // From the event loop: the combo box uses itself after its signal and a change may rebuild the panel
    if (m_fontCombo && index >= 0)
    {
        QMetaObject::invokeMethod(this, &PDFAppPageNumbersToolGUI::applyFontFamily, Qt::QueuedConnection, m_fontCombo->itemData(index).toString());
    }
}

void PDFAppPageNumbersToolGUI::applyFontFamily(const QString& family)
{
    PDFAppToolParameterModel* model = getModel();
    if (model && !family.isEmpty() && family != getFamily())
    {
        // The model announces the change (the last call)
        model->setValue(PDFAppToolGUIPageNumbersHelper::name(PDFDocumentToolPageNumbers::PARAMETER_FONT_FAMILY), family);
    }
}

void PDFAppPageNumbersToolGUI::onFontDatabaseChanged()
{
    m_isFamiliesStale = true;
    updateFamilies();
}

void PDFAppPageNumbersToolGUI::onColorSelected(const QColor& color)
{
    PDFAppToolParameterModel* model = getModel();
    if (model && color.isValid())
    {
        // The model announces the change (the last call)
        model->setValue(PDFAppToolGUIPageNumbersHelper::name(PDFDocumentToolPageNumbers::PARAMETER_COLOR), color);
    }
}

QRectF PDFAppPageNumbersToolGUI::getCustomBoxMM(const QRectF& rect) const
{
    using Helper = PDFAppToolGUIPageNumbersHelper;

    const PDFPage* page = getPage(m_previewPage);
    if (!page)
    {
        return QRectF();
    }

    // The box of the visible page in millimeters; on a mirrored page the box of the values is the mirror of the shown box
    const qreal factor = page->getMillimetersToUnits();
    const QSizeF pageSizeMM = PDFPageGeometry::getShownSizeMM(page);
    QRectF box(rect.left() / factor, rect.top() / factor, rect.width() / factor, rect.height() / factor);
    if (isPreviewMirrored())
    {
        box = PDFDocumentToolPageNumbers::getMirroredBox(pageSizeMM, box);
    }

    // Rounded to 0.01 mm, never outside of the page by the rounding (checkCustomBox)
    const double left = qBound(0.0, Helper::roundMM(box.left()), pageSizeMM.width());
    const double top = qBound(0.0, Helper::roundMM(box.top()), pageSizeMM.height());
    const double width = qMin(Helper::roundMM(box.width()), std::floor((pageSizeMM.width() - left) * 100.0) / 100.0);
    const double height = qMin(Helper::roundMM(box.height()), std::floor((pageSizeMM.height() - top) * 100.0) / 100.0);
    return QRectF(left, top, width, height);
}

void PDFAppPageNumbersToolGUI::onOverlayRectChanged(const QRectF& rect)
{
    // During a drag only the caption says the size (the values change at its end)
    const PDFPage* page = getPage(m_previewPage);
    if (page && m_canvas)
    {
        const qreal factor = page->getMillimetersToUnits();
        m_canvas->setCaption(0, tr("Box %1 × %2 pt · drag the box or its corners").arg(PDFAppLocale::formatNumber(PDFAppToolGUIPageNumbersHelper::toPoints(rect.width() / factor)),
                                                                                         PDFAppLocale::formatNumber(PDFAppToolGUIPageNumbersHelper::toPoints(rect.height() / factor))));
    }
}

void PDFAppPageNumbersToolGUI::onOverlayRectChosen(const QRectF& rect)
{
    using Helper = PDFAppToolGUIPageNumbersHelper;
    using Tool = PDFDocumentToolPageNumbers;

    PDFAppToolParameterModel* model = getModel();
    const QRectF box = getCustomBoxMM(rect);
    if (!model || box.isEmpty() || m_isDeciding || m_isRunning)
    {
        return;
    }

    // The box of the user is a custom box of the first selected page (the reference page) in millimeters: one undo step
    m_isPlaced = true;
    QVariantMap values;
    values.insert(Helper::name(Tool::PARAMETER_POSITION), Helper::name(Tool::POSITION_CUSTOM));
    values.insert(Helper::name(Tool::PARAMETER_LEFT), box.left());
    values.insert(Helper::name(Tool::PARAMETER_TOP), box.top());
    values.insert(Helper::name(Tool::PARAMETER_WIDTH), box.width());
    values.insert(Helper::name(Tool::PARAMETER_HEIGHT), box.height());

    // The model announces the change (the last call); the same box announces nothing, the parts follow the new state
    const QVariantMap current = model->getValues();
    bool isChanged = false;
    for (auto it = values.cbegin(); it != values.cend(); ++it)
    {
        isChanged = isChanged || current.value(it.key()) != it.value();
    }
    if (!isChanged)
    {
        updateAll();
        return;
    }
    model->setValues(values);
}

void PDFAppPageNumbersToolGUI::onOverlayDrawingChanged()
{
    // The caption and the status text say the next click
    updateAll();
}

void PDFAppPageNumbersToolGUI::onOverlayDragFinished()
{
    // A drag without a change (Esc, a release at its start): the box and the caption of the values again
    updateTool();
}

}   // namespace pdf

#include "moc_pdfapptoolgui_pagenumbers.cpp"
