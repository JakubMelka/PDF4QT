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

#include "pdfdocumenttool_pagenumbers.h"

#include "pdfcontentfonts.h"
#include "pdfcontentstructure.h"
#include "pdfcontenttext.h"
#include "pdfdocmdppermissions.h"
#include "pdfdocumentpageoperations.h"
#include "pdfdocumenttool_geometry.h"
#include "pdfdocumenttool_merge.h"
#include "pdfform.h"
#include "pdfoperationcontrol.h"
#include "pdfpage.h"
#include "pdfpagegeometry.h"
#include "pdfpagesizepresets.h"

#include <QFileInfo>
#include <QFont>
#include <QFontDatabase>
#include <QJsonArray>
#include <QLocale>
#include <QRawFont>

#include <algorithm>
#include <cmath>
#include <set>
#include <string>

namespace pdf
{

/// Helpers of Add Page Numbers
class PDFDocumentToolPageNumbersHelper
{
public:
    PDFDocumentToolPageNumbersHelper() = delete;

    using Tool = PDFDocumentToolPageNumbers;
    using Anchor = PDFContentAppenderLinePlacement::HorizontalAnchor;

    /// A value written by the user may differ from the frame by the rounding of a conversion
    static constexpr double TOLERANCE_MM = 0.01;

    /// A move of a box smaller than this is no move (the arithmetic of the presets)
    static constexpr double MOVE_TOLERANCE_MM = 1e-6;

    /// The most reasons of pages named in a text of a failure
    static constexpr int MAXIMUM_REASONS = 5;

    static QString name(const char* parameter)
    {
        return QString::fromLatin1(parameter);
    }

    /// The styles: the id and the style
    static std::vector<std::pair<const char*, PDFPageLabel::NumberingStyle>> getStyles()
    {
        return {
            { Tool::STYLE_ARABIC, PDFPageLabel::NumberingStyle::DecimalArabic },
            { Tool::STYLE_ROMAN_UPPER, PDFPageLabel::NumberingStyle::UppercaseRoman },
            { Tool::STYLE_ROMAN_LOWER, PDFPageLabel::NumberingStyle::LowercaseRoman },
            { Tool::STYLE_LETTERS_UPPER, PDFPageLabel::NumberingStyle::UppercaseLetters },
            { Tool::STYLE_LETTERS_LOWER, PDFPageLabel::NumberingStyle::LowercaseLetters },
        };
    }

    /// The translated title of a position ("Bottom center", 545:22680)
    static QString getPositionTitle(const QString& position)
    {
        if (position == QLatin1String(Tool::POSITION_TOP_LEFT))
        {
            return Tool::tr("Top left");
        }
        if (position == QLatin1String(Tool::POSITION_TOP_CENTER))
        {
            return Tool::tr("Top center");
        }
        if (position == QLatin1String(Tool::POSITION_TOP_RIGHT))
        {
            return Tool::tr("Top right");
        }
        if (position == QLatin1String(Tool::POSITION_BOTTOM_LEFT))
        {
            return Tool::tr("Bottom left");
        }
        if (position == QLatin1String(Tool::POSITION_BOTTOM_RIGHT))
        {
            return Tool::tr("Bottom right");
        }
        if (position == QLatin1String(Tool::POSITION_CUSTOM))
        {
            return Tool::tr("Custom");
        }
        return Tool::tr("Bottom center");
    }

    /// The name of a color for the fact of the font ("black"; the neighboring Redact names black and white too)
    static QString getColorName(const QColor& color)
    {
        if (color.rgb() == qRgb(0, 0, 0))
        {
            return Tool::tr("black");
        }
        if (color.rgb() == qRgb(255, 255, 255))
        {
            return Tool::tr("white");
        }
        return color.name(QColor::HexRgb).toUpper();
    }

    /// A length in points for a text: at most one decimal place, no trailing zero, in the default locale of the process
    static QString formatPoints(double points)
    {
        const double rounded = std::round(points * 10.0) / 10.0;
        const bool isWhole = std::abs(rounded - std::round(rounded)) < 1e-9;
        return QLocale().toString(rounded, 'f', isWhole ? 0 : 1);
    }

    /// The color of the text: a gray for a gray color, else RGB (a device color of AddText)
    static PDFContentColorValue getFillColor(const QColor& color)
    {
        PDFContentColorValue value;
        if (color.red() == color.green() && color.green() == color.blue())
        {
            value.deviceSpace = "DeviceGray";
            value.components = { color.redF() };
        }
        else
        {
            value.deviceSpace = "DeviceRGB";
            value.components = { color.redF(), color.greenF(), color.blueF() };
        }
        return value;
    }

    /// The literal characters of a format and whether it has the two tokens (formatNumber reads it the same way)
    struct FormatParts
    {
        std::u32string literal;
        bool hasNumber = false;
        bool hasTotal = false;
    };

    static FormatParts getFormatParts(const QString& format)
    {
        FormatParts parts;
        QString literal;
        for (qsizetype i = 0; i < format.size(); ++i)
        {
            const QChar character = format[i];
            if (character == Tool::TOKEN_NUMBER || character == Tool::TOKEN_TOTAL)
            {
                if (i + 1 < format.size() && format[i + 1] == character)
                {
                    literal += character;
                    ++i;
                    continue;
                }
                (character == Tool::TOKEN_NUMBER ? parts.hasNumber : parts.hasTotal) = true;
                continue;
            }
            literal += character;
        }

        for (const uint value : literal.toUcs4())
        {
            parts.literal.push_back(char32_t(value));
        }
        return parts;
    }

    /// The characters a style writes
    static QString getStyleCharacters(PDFPageLabel::NumberingStyle style)
    {
        switch (style)
        {
            case PDFPageLabel::NumberingStyle::None:
                return QString();
            case PDFPageLabel::NumberingStyle::DecimalArabic:
                return QStringLiteral("0123456789");
            case PDFPageLabel::NumberingStyle::UppercaseRoman:
                return QStringLiteral("IVXLCDM");
            case PDFPageLabel::NumberingStyle::LowercaseRoman:
                return QStringLiteral("ivxlcdm");
            case PDFPageLabel::NumberingStyle::UppercaseLetters:
                return QStringLiteral("ABCDEFGHIJKLMNOPQRSTUVWXYZ");
            case PDFPageLabel::NumberingStyle::LowercaseLetters:
                return QStringLiteral("abcdefghijklmnopqrstuvwxyz");
        }
        return QString();
    }

    /// The page numbers (from 1) for MCP
    static QJsonArray getPageNumbers(const std::vector<PDFInteger>& pages)
    {
        QJsonArray numbers;
        for (const PDFInteger page : pages)
        {
            numbers.append(qint64(page + 1));
        }
        return numbers;
    }

    /// The reasons of the first pages for a text ("Page 3: ..."), at most MAXIMUM_REASONS and "…"
    static QString getReasons(const std::vector<PDFDocumentToolPageProblem>& problems)
    {
        QStringList texts;
        for (const PDFDocumentToolPageProblem& problem : problems)
        {
            if (texts.size() >= MAXIMUM_REASONS)
            {
                texts << QStringLiteral("…");
                break;
            }
            texts << Tool::tr("Page %1: %2").arg(problem.pageIndex + 1).arg(problem.message);
        }
        return texts.join(QLatin1Char(' '));
    }

    /// The page selection of the parameter follows the page objects
    static void mapSelection(QVariantMap* parameters, const char* parameter, const PDFDocument* from, const std::vector<PDFInteger>& pageMap)
    {
        const QString key = name(parameter);
        if (!parameters->contains(key))
        {
            return;
        }

        QString error;
        const std::optional<PDFDocumentToolPageSelection> selection = PDFDocumentToolPageSelection::fromVariant(parameters->value(key), &error);
        if (selection)
        {
            parameters->insert(key, selection->mapPages(from, pageMap).toVariant());
        }
    }

    /// The character for a text ("ß (U+00DF)")
    static QString describeCharacter(char32_t character)
    {
        return Tool::tr("%1 (U+%2)").arg(QString::fromUcs4(&character, 1), QStringLiteral("%1").arg(uint(character), 4, 16, QLatin1Char('0')).toUpper());
    }
};

// ------------------------------------------------------------------ the pure functions

PDFDocumentToolPageNumberSettings PDFDocumentToolPageNumbers::getSettings(const QVariantMap& parameters)
{
    using Helper = PDFDocumentToolPageNumbersHelper;

    PDFDocumentToolPageNumberSettings settings;
    settings.style = getStyle(parameters.value(Helper::name(PARAMETER_STYLE)).toString());
    settings.format = parameters.value(Helper::name(PARAMETER_FORMAT), QString::fromLatin1(DEFAULT_FORMAT)).toString();
    settings.firstNumber = parameters.value(Helper::name(PARAMETER_FIRST_NUMBER), qlonglong(1)).toLongLong();
    settings.position = parameters.value(Helper::name(PARAMETER_POSITION), QString::fromLatin1(POSITION_BOTTOM_CENTER)).toString();
    settings.distanceMM = parameters.value(Helper::name(PARAMETER_DISTANCE), DEFAULT_DISTANCE_MM).toDouble();
    settings.boxMM = QRectF(parameters.value(Helper::name(PARAMETER_LEFT), 20.0).toDouble(),
                            parameters.value(Helper::name(PARAMETER_TOP), 20.0).toDouble(),
                            parameters.value(Helper::name(PARAMETER_WIDTH), DEFAULT_BOX_WIDTH_MM).toDouble(),
                            parameters.value(Helper::name(PARAMETER_HEIGHT), DEFAULT_BOX_HEIGHT_MM).toDouble());
    settings.isMirrored = parameters.value(Helper::name(PARAMETER_MIRROR)).toBool();
    settings.alignment = getAlignment(parameters.value(Helper::name(PARAMETER_ALIGNMENT), QString::fromLatin1(ALIGNMENT_CENTER)).toString());
    settings.fontFamily = parameters.value(Helper::name(PARAMETER_FONT_FAMILY)).toString();
    settings.fontSize = parameters.value(Helper::name(PARAMETER_FONT_SIZE), DEFAULT_FONT_SIZE).toDouble();
    const QColor color = parameters.value(Helper::name(PARAMETER_COLOR)).value<QColor>();
    settings.color = color.isValid() ? color : QColor(0, 0, 0);
    return settings;
}

PDFPageLabel::NumberingStyle PDFDocumentToolPageNumbers::getStyle(const QString& id)
{
    for (const auto& [styleId, style] : PDFDocumentToolPageNumbersHelper::getStyles())
    {
        if (id == QLatin1String(styleId))
        {
            return style;
        }
    }
    return PDFPageLabel::NumberingStyle::DecimalArabic;
}

QString PDFDocumentToolPageNumbers::getStyleId(PDFPageLabel::NumberingStyle style)
{
    for (const auto& [styleId, styleValue] : PDFDocumentToolPageNumbersHelper::getStyles())
    {
        if (style == styleValue)
        {
            return QString::fromLatin1(styleId);
        }
    }
    return QString::fromLatin1(STYLE_ARABIC);
}

PDFContentAppenderLinePlacement::HorizontalAnchor PDFDocumentToolPageNumbers::getAlignment(const QString& id)
{
    if (id == QLatin1String(ALIGNMENT_LEFT))
    {
        return PDFContentAppenderLinePlacement::HorizontalAnchor::Left;
    }
    if (id == QLatin1String(ALIGNMENT_RIGHT))
    {
        return PDFContentAppenderLinePlacement::HorizontalAnchor::Right;
    }
    return PDFContentAppenderLinePlacement::HorizontalAnchor::Center;
}

QString PDFDocumentToolPageNumbers::formatNumber(const QString& format, PDFPageLabel::NumberingStyle style, PDFInteger number, PDFInteger total)
{
    // Bound of the work: one pass over the format (at most MAXIMUM_FORMAT_LENGTH characters after the validation)
    QString result;
    for (qsizetype i = 0; i < format.size(); ++i)
    {
        const QChar character = format[i];
        if (character != TOKEN_NUMBER && character != TOKEN_TOTAL)
        {
            result += character;
            continue;
        }

        // A doubled token is the literal character
        if (i + 1 < format.size() && format[i + 1] == character)
        {
            result += character;
            ++i;
            continue;
        }

        // ISO 32000-2, 12.4.2, Table 161; the total in arabic digits, no thousands separator (decision 2)
        result += character == TOKEN_NUMBER ? PDFPageLabel::formatPageNumber(style, number) : QString::number(total);
    }
    return result;
}

QString PDFDocumentToolPageNumbers::checkFormat(const QString& format)
{
    if (format.trimmed().isEmpty())
    {
        return tr("Type the format of the numbers.");
    }

    if (format.size() > MAXIMUM_FORMAT_LENGTH)
    {
        return tr("The format is longer than %1 characters.").arg(MAXIMUM_FORMAT_LENGTH);
    }

    // The line breaks of a typed text (PDFContentTextCommands) and the other separators of lines
    for (const QChar character : format)
    {
        const char16_t value = character.unicode();
        if (value == u'\n' || value == u'\r' || value == 0x2028 || value == 0x2029 || value == 0x0085 || value == 0x000B || value == 0x000C)
        {
            return tr("The format must be one line.");
        }
    }

    for (qsizetype i = 0; i < format.size(); ++i)
    {
        const QChar character = format[i];
        if (character.isHighSurrogate() && i + 1 < format.size() && format[i + 1].isLowSurrogate())
        {
            const char32_t codePoint = QChar::surrogateToUcs4(character, format[i + 1]);
            if (PDFContentTextModel::isRefusedCharacter(codePoint))
            {
                return tr("The format has a character, which cannot be written: %1.").arg(PDFDocumentToolPageNumbersHelper::describeCharacter(codePoint));
            }
            ++i;
            continue;
        }

        // A lone surrogate is a refused character too
        if (character.isSurrogate() || PDFContentTextModel::isRefusedCharacter(char32_t(character.unicode())))
        {
            return tr("The format has a character, which cannot be written: %1.").arg(QStringLiteral("U+%1").arg(uint(character.unicode()), 4, 16, QLatin1Char('0')).toUpper());
        }
    }
    return QString();
}

QString PDFDocumentToolPageNumbers::checkNumbers(PDFPageLabel::NumberingStyle style, PDFInteger firstNumber, PDFInteger count)
{
    if (firstNumber < 1 || firstNumber > MAXIMUM_STYLED_NUMBER)
    {
        return tr("The first number can be 1 to %1.").arg(MAXIMUM_STYLED_NUMBER);
    }

    const PDFInteger lastNumber = firstNumber + std::max(count, PDFInteger(1)) - 1;
    switch (style)
    {
        case PDFPageLabel::NumberingStyle::UppercaseRoman:
        case PDFPageLabel::NumberingStyle::LowercaseRoman:
            if (lastNumber > MAXIMUM_STYLED_NUMBER)
            {
                return tr("Roman numerals go up to %1 (MMMCMXCIX); the last page would get the number %2. Choose the arabic style or fewer pages.").arg(MAXIMUM_STYLED_NUMBER).arg(lastNumber);
            }
            break;

        case PDFPageLabel::NumberingStyle::UppercaseLetters:
        case PDFPageLabel::NumberingStyle::LowercaseLetters:
            if (lastNumber > MAXIMUM_LETTER_NUMBER)
            {
                return tr("Letters go up to the number %1; the last page would get the number %2. Choose the arabic style or fewer pages.").arg(MAXIMUM_LETTER_NUMBER).arg(lastNumber);
            }
            break;

        case PDFPageLabel::NumberingStyle::None:
        case PDFPageLabel::NumberingStyle::DecimalArabic:
            break;
    }
    return QString();
}

QRectF PDFDocumentToolPageNumbers::getPresetBox(const QSizeF& pageSizeMM, const QString& position, PDFReal distanceMM, const QSizeF& boxSizeMM)
{
    const PDFReal width = boxSizeMM.width();
    const PDFReal height = boxSizeMM.height();
    const bool isTop = position == QLatin1String(POSITION_TOP_LEFT) || position == QLatin1String(POSITION_TOP_CENTER) || position == QLatin1String(POSITION_TOP_RIGHT);
    const bool isLeft = position == QLatin1String(POSITION_TOP_LEFT) || position == QLatin1String(POSITION_BOTTOM_LEFT);
    const bool isRight = position == QLatin1String(POSITION_TOP_RIGHT) || position == QLatin1String(POSITION_BOTTOM_RIGHT);

    // The distance from the edges the box touches; a center preset is in the middle of the width
    const PDFReal left = isLeft ? distanceMM : (isRight ? pageSizeMM.width() - distanceMM - width : 0.5 * (pageSizeMM.width() - width));
    const PDFReal top = isTop ? distanceMM : pageSizeMM.height() - distanceMM - height;
    return QRectF(left, top, width, height);
}

QRectF PDFDocumentToolPageNumbers::getCustomBox(const QSizeF& pageSizeMM, const QSizeF& referenceSizeMM, const QRectF& boxMM)
{
    // The corner of the quadrant of the center of the box on the reference page (a center on a middle line: left, top)
    const QPointF center = boxMM.center();
    const bool isLeft = center.x() <= 0.5 * referenceSizeMM.width();
    const bool isTop = center.y() <= 0.5 * referenceSizeMM.height();

    const PDFReal left = isLeft ? boxMM.left() : pageSizeMM.width() - (referenceSizeMM.width() - boxMM.right()) - boxMM.width();
    const PDFReal top = isTop ? boxMM.top() : pageSizeMM.height() - (referenceSizeMM.height() - boxMM.bottom()) - boxMM.height();
    return QRectF(left, top, boxMM.width(), boxMM.height());
}

QRectF PDFDocumentToolPageNumbers::getMirroredBox(const QSizeF& pageSizeMM, const QRectF& boxMM)
{
    return QRectF(pageSizeMM.width() - boxMM.right(), boxMM.top(), boxMM.width(), boxMM.height());
}

QRectF PDFDocumentToolPageNumbers::getBoxInside(const QSizeF& pageSizeMM, const QRectF& boxMM, bool* isMoved)
{
    using Helper = PDFDocumentToolPageNumbersHelper;

    // A side larger than the page is cut to the page, so the anchor of every alignment stays on the page; then the box
    // is moved inside
    const PDFReal width = std::min(boxMM.width(), pageSizeMM.width());
    const PDFReal height = std::min(boxMM.height(), pageSizeMM.height());
    const PDFReal left = std::max(std::min(boxMM.left(), pageSizeMM.width() - width), 0.0);
    const PDFReal top = std::max(std::min(boxMM.top(), pageSizeMM.height() - height), 0.0);

    if (isMoved)
    {
        *isMoved = std::abs(left - boxMM.left()) > Helper::MOVE_TOLERANCE_MM || std::abs(top - boxMM.top()) > Helper::MOVE_TOLERANCE_MM ||
                   std::abs(width - boxMM.width()) > Helper::MOVE_TOLERANCE_MM || std::abs(height - boxMM.height()) > Helper::MOVE_TOLERANCE_MM;
    }
    return QRectF(left, top, width, height);
}

QString PDFDocumentToolPageNumbers::checkCustomBox(const PDFPage* referencePage, const QRectF& boxMM)
{
    using Helper = PDFDocumentToolPageNumbersHelper;
    const auto format = PDFDocumentToolNewDocument::formatMillimeters;

    if (!referencePage)
    {
        return tr("There is no page.");
    }
    for (const double value : { boxMM.left(), boxMM.top(), boxMM.width(), boxMM.height() })
    {
        if (!std::isfinite(value))
        {
            return tr("Type the left edge, the top edge, the width and the height of the number box.");
        }
    }

    const QSizeF page = PDFPageGeometry::getShownSizeMM(referencePage);
    if (boxMM.left() < -Helper::TOLERANCE_MM)
    {
        return tr("The left edge %1 mm is outside the page. The left edge can be 0 mm at least.").arg(format(boxMM.left()));
    }
    if (boxMM.top() < -Helper::TOLERANCE_MM)
    {
        return tr("The top edge %1 mm is outside the page. The top edge can be 0 mm at least.").arg(format(boxMM.top()));
    }
    if (boxMM.left() >= page.width())
    {
        return tr("Left %1 mm is outside the %2 mm wide page.").arg(format(boxMM.left()), format(page.width()));
    }
    if (boxMM.top() >= page.height())
    {
        return tr("Top %1 mm is outside the %2 mm high page.").arg(format(boxMM.top()), format(page.height()));
    }
    if (boxMM.left() + boxMM.width() > page.width() + Helper::TOLERANCE_MM)
    {
        return tr("Left %1 mm + width %2 mm ends %3 mm outside the %4 mm wide page. The width can be %5 mm at most.")
                .arg(format(boxMM.left()), format(boxMM.width()), format(boxMM.left() + boxMM.width() - page.width()), format(page.width()), format(page.width() - boxMM.left()));
    }
    if (boxMM.top() + boxMM.height() > page.height() + Helper::TOLERANCE_MM)
    {
        return tr("Top %1 mm + height %2 mm ends %3 mm outside the %4 mm high page. The height can be %5 mm at most.")
                .arg(format(boxMM.top()), format(boxMM.height()), format(boxMM.top() + boxMM.height() - page.height()), format(page.height()), format(page.height() - boxMM.top()));
    }
    return QString();
}

PDFInteger PDFDocumentToolPageNumbers::getReferencePage(const PDFDocument* document, const QVariantMap& parameters, const std::vector<PDFInteger>& pages)
{
    const PDFInteger pageNumber = parameters.value(PDFDocumentToolPageNumbersHelper::name(PARAMETER_REFERENCE_PAGE)).toLongLong();
    if (document && pageNumber >= 1 && size_t(pageNumber) <= document->getCatalog()->getPageCount())
    {
        return pageNumber - 1;
    }
    return pages.empty() ? 0 : pages.front();
}

PDFDocumentToolPageNumberPlacement PDFDocumentToolPageNumbers::computePlacement(const PDFPage* page,
                                                                               PDFInteger pageIndex,
                                                                               const PDFDocumentToolPageNumberSettings& settings,
                                                                               PDFInteger number,
                                                                               PDFInteger total,
                                                                               const QSizeF& referenceSizeMM)
{
    using Anchor = PDFContentAppenderLinePlacement::HorizontalAnchor;

    PDFDocumentToolPageNumberPlacement placement;
    placement.pageIndex = pageIndex;
    placement.number = number;
    placement.text = formatNumber(settings.format, settings.style, number, total);
    if (!page)
    {
        return placement;
    }

    // The visible page (decision 4): the crop box cut by the media box, turned by /Rotate, millimeters of the paper
    const QRectF visibleBox = page->getEffectiveCropBox();
    const QSizeF pageSizeMM = PDFPageGeometry::getShownSizeMM(page);
    // The user unit the page is shown with (PDFPage::getEffectiveUserUnit: a value outside of 0.1 ... 75000 is 1) - the
    // same value the box and the anchor use (getMillimetersToUnits), so the size and the place agree
    const PDFReal factor = page->getMillimetersToUnits();
    const PDFReal userUnit = page->getEffectiveUserUnit();
    if (!(pageSizeMM.width() > 0.0) || !(pageSizeMM.height() > 0.0) || !std::isfinite(pageSizeMM.width()) || !std::isfinite(pageSizeMM.height()) ||
        !(factor > 0.0) || !std::isfinite(factor) || !(userUnit > 0.0) || !std::isfinite(userUnit))
    {
        return placement;
    }
    placement.pageSizeMM = pageSizeMM;

    QRectF box = settings.isCustom() ? getCustomBox(pageSizeMM, referenceSizeMM, settings.boxMM)
                                     : getPresetBox(pageSizeMM, settings.position, settings.distanceMM, settings.boxMM.size());

    // Mirror on even pages: the even page numbers of the document (the left pages of a book)
    Anchor alignment = settings.alignment;
    if (settings.isMirrored && (pageIndex + 1) % 2 == 0)
    {
        box = getMirroredBox(pageSizeMM, box);
        if (alignment == Anchor::Left)
        {
            alignment = Anchor::Right;
        }
        else if (alignment == Anchor::Right)
        {
            alignment = Anchor::Left;
        }
    }

    box = getBoxInside(pageSizeMM, box, &placement.isMovedInside);
    placement.boxMM = box;

    // The anchor: the edge of the alignment, vertically the middle of the box (the middle of the line, contract 7)
    PDFReal anchorX = box.center().x();
    switch (alignment)
    {
        case Anchor::Left:
            anchorX = box.left();
            break;
        case Anchor::Center:
            break;
        case Anchor::Right:
            anchorX = box.right();
            break;
    }
    placement.anchorMM = QPointF(anchorX, box.center().y());

    const QTransform shownToUser = PDFPageGeometry::getShownToUserTransform(visibleBox, page->getPageRotation());
    placement.anchor = shownToUser.map(placement.anchorMM * factor);

    // Upright for the reader: /Rotate turns the page clockwise when it is displayed (ISO 32000-2, 7.7.3.3, Table 31),
    // so the base line is turned counterclockwise in the page space by the same angle
    placement.line.horizontalAnchor = alignment;
    placement.line.verticalAnchor = PDFContentAppenderLinePlacement::VerticalAnchor::Middle;
    switch (page->getPageRotation())
    {
        case PageRotation::None:
            placement.line.rotation = 0;
            break;
        case PageRotation::Rotate90:
            placement.line.rotation = 90;
            break;
        case PageRotation::Rotate180:
            placement.line.rotation = 180;
            break;
        case PageRotation::Rotate270:
            placement.line.rotation = 270;
            break;
    }

    // Points of the paper: a unit of the page is UserUnit / 72 inch (ISO 32000-2, 14.11.2.1 ... Table 31)
    placement.fontSize = settings.fontSize / userUnit;

    // Decision 3: the upper half of the visible page is the header (ISO 32000-2, 14.8.2.2.2)
    placement.artifactSubtype = box.center().y() < 0.5 * pageSizeMM.height() ? QByteArray("Header") : QByteArray("Footer");

    for (const PDFReal value : { placement.anchor.x(), placement.anchor.y(), placement.fontSize })
    {
        if (!std::isfinite(value))
        {
            return placement;
        }
    }

    placement.isValid = true;
    return placement;
}

PDFDocumentToolPageNumberPlacement PDFDocumentToolPageNumbers::getPlacement(const PDFDocument* document, const QVariantMap& parameters, PDFInteger pageIndex)
{
    PDFDocumentToolPageNumberPlacement invalid;
    invalid.pageIndex = pageIndex;
    if (!document || pageIndex < 0 || size_t(pageIndex) >= document->getCatalog()->getPageCount())
    {
        return invalid;
    }

    QString error;
    const std::vector<PDFInteger> pages = PDFDocumentToolGeometry::getPages(document, parameters, &error);
    const auto it = std::lower_bound(pages.cbegin(), pages.cend(), pageIndex);
    const PDFDocumentToolPageNumberSettings settings = getSettings(parameters);
    if (it == pages.cend() || *it != pageIndex || !checkFormat(settings.format).isEmpty())
    {
        return invalid;
    }

    const PDFCatalog* catalog = document->getCatalog();
    const PDFPage* referencePage = catalog->getPage(size_t(getReferencePage(document, parameters, pages)));
    const QSizeF referenceSizeMM = referencePage ? PDFPageGeometry::getShownSizeMM(referencePage) : QSizeF();
    const PDFInteger position = PDFInteger(std::distance(pages.cbegin(), it));
    PDFDocumentToolPageNumberPlacement placement = computePlacement(catalog->getPage(size_t(pageIndex)), pageIndex, settings, settings.firstNumber + position,
                                                                    PDFInteger(catalog->getPageCount()), referenceSizeMM);
    placement.line.capHeight = getCapHeight(settings.fontFamily);
    return placement;
}

PDFReal PDFDocumentToolPageNumbers::getCapHeight(const QString& family)
{
    // The face Qt gives for the family (the font of a new text asks the same request: the family only); its cap height
    // is "OS/2" sCapHeight, else the height of "H" measured by the font engine. For a face the provider writes, it is
    // the cap height of the written glyphs; else (a face refused by its fsType, glyphs from the fallback fonts) it is
    // still the family's value - a known limit of hundredths of an em
    constexpr int PIXEL_SIZE = 1000;
    QFont font = family.isEmpty() ? QFont() : QFont(family);
    font.setPixelSize(PIXEL_SIZE);
    const QRawFont rawFont = QRawFont::fromFont(font);
    const PDFReal capHeight = rawFont.isValid() ? PDFReal(rawFont.capHeight()) / PIXEL_SIZE : 0.0;
    return PDFContentAppender::isCapHeight(capHeight) ? capHeight : PDFContentAppender::DEFAULT_CAP_HEIGHT;
}

char32_t PDFDocumentToolPageNumbers::findCharacterWithoutFont(const PDFDocument* document, const PDFDocumentToolPageNumberSettings& settings)
{
    using Helper = PDFDocumentToolPageNumbersHelper;

    // The characters every number can have: the literal ones of the format (at most MAXIMUM_FORMAT_LENGTH), those of
    // the style, the digits of the total - each asked once
    const Helper::FormatParts parts = Helper::getFormatParts(settings.format);
    std::set<char32_t> characters(parts.literal.cbegin(), parts.literal.cend());
    QString numberCharacters;
    if (parts.hasNumber)
    {
        numberCharacters += Helper::getStyleCharacters(settings.style);
    }
    if (parts.hasTotal)
    {
        numberCharacters += Helper::getStyleCharacters(PDFPageLabel::NumberingStyle::DecimalArabic);
    }
    for (const uint value : numberCharacters.toUcs4())
    {
        characters.insert(char32_t(value));
    }

    // The provider asks the system without a session (PDFContentFontProvider::hasGlyph: nothing is created)
    PDFContentFontProvider provider(document);
    PDFContentFontRequest request;
    request.family = settings.fontFamily;
    for (const char32_t character : characters)
    {
        if (!provider.hasGlyph(character, request))
        {
            return character;
        }
    }
    return 0;
}

// ------------------------------------------------------------------ the tool

QString PDFDocumentToolPageNumbers::getId() const
{
    return QString::fromLatin1(TOOL_ID);
}

PDFDocumentToolParameterDefinitions PDFDocumentToolPageNumbers::getParameters() const
{
    using Definition = PDFDocumentToolParameterDefinition;
    using Helper = PDFDocumentToolPageNumbersHelper;
    constexpr double maximumLength = PDFPageSizePresets::MAXIMUM_SIDE_MILLIMETERS;

    PDFDocumentToolParameterDefinitions definitions;
    definitions.push_back(Definition::createPageSelection(tr, Helper::name(PARAMETER_PAGES), QT_TR_NOOP("Pages to number"),
                                                          QT_TR_NOOP("The pages, which get a number; they are numbered in their order")).setStored(false));
    definitions.push_back(Definition::createEnum(tr, Helper::name(PARAMETER_STYLE), QT_TR_NOOP("Style"), QT_TR_NOOP("How the number of a page is written (@ of the format)"),
                                                 {
                                                     { QString::fromLatin1(STYLE_ARABIC), QT_TR_NOOP("Arabic"), QT_TR_NOOP("1, 2, 3") },
                                                     { QString::fromLatin1(STYLE_ROMAN_UPPER), QT_TR_NOOP("Roman uppercase"), QT_TR_NOOP("I, II, III") },
                                                     { QString::fromLatin1(STYLE_ROMAN_LOWER), QT_TR_NOOP("Roman lowercase"), QT_TR_NOOP("i, ii, iii") },
                                                     { QString::fromLatin1(STYLE_LETTERS_UPPER), QT_TR_NOOP("Letters uppercase"), QT_TR_NOOP("A, B, C") },
                                                     { QString::fromLatin1(STYLE_LETTERS_LOWER), QT_TR_NOOP("Letters lowercase"), QT_TR_NOOP("a, b, c") },
                                                 },
                                                 QString::fromLatin1(STYLE_ARABIC)));
    definitions.push_back(Definition::createString(tr, Helper::name(PARAMETER_FORMAT), QT_TR_NOOP("Format"),
                                                   QT_TR_NOOP("The text of a number: @ is the number of the page in the style, # the count of the pages of the document; @@ writes @, ## writes #"),
                                                   QString::fromLatin1(DEFAULT_FORMAT), MAXIMUM_FORMAT_LENGTH));
    definitions.push_back(Definition::createInteger(tr, Helper::name(PARAMETER_FIRST_NUMBER), QT_TR_NOOP("First number"),
                                                    QT_TR_NOOP("The number of the first selected page; the next selected page gets the number after it"),
                                                    1, 1, MAXIMUM_STYLED_NUMBER));
    definitions.push_back(Definition::createEnum(tr, Helper::name(PARAMETER_POSITION), QT_TR_NOOP("Position"), QT_TR_NOOP("Where the box of the number is on the page as it is shown"),
                                                 {
                                                     { QString::fromLatin1(POSITION_TOP_LEFT), QT_TR_NOOP("Top left"), QT_TR_NOOP("In the top margin at the left edge") },
                                                     { QString::fromLatin1(POSITION_TOP_CENTER), QT_TR_NOOP("Top center"), QT_TR_NOOP("In the middle of the top margin") },
                                                     { QString::fromLatin1(POSITION_TOP_RIGHT), QT_TR_NOOP("Top right"), QT_TR_NOOP("In the top margin at the right edge") },
                                                     { QString::fromLatin1(POSITION_BOTTOM_LEFT), QT_TR_NOOP("Bottom left"), QT_TR_NOOP("In the bottom margin at the left edge") },
                                                     { QString::fromLatin1(POSITION_BOTTOM_CENTER), QT_TR_NOOP("Bottom center"), QT_TR_NOOP("In the middle of the bottom margin") },
                                                     { QString::fromLatin1(POSITION_BOTTOM_RIGHT), QT_TR_NOOP("Bottom right"), QT_TR_NOOP("In the bottom margin at the right edge") },
                                                     { QString::fromLatin1(POSITION_CUSTOM), QT_TR_NOOP("Custom"), QT_TR_NOOP("The box drawn on the page or typed by its position and size") },
                                                 },
                                                 QString::fromLatin1(POSITION_BOTTOM_CENTER)));
    definitions.push_back(Definition::createReal(tr, Helper::name(PARAMETER_DISTANCE), QT_TR_NOOP("Distance from the edge"),
                                                 QT_TR_NOOP("The distance of the box from the edges of the page it touches, in millimeters (a position other than custom)"),
                                                 DEFAULT_DISTANCE_MM, 0.0, maximumLength));
    definitions.push_back(Definition::createReal(tr, Helper::name(PARAMETER_LEFT), QT_TR_NOOP("Left"),
                                                 QT_TR_NOOP("Left edge of the box from the left side of the reference page as it is shown, in millimeters (custom)"),
                                                 20.0, 0.0, maximumLength));
    definitions.push_back(Definition::createReal(tr, Helper::name(PARAMETER_TOP), QT_TR_NOOP("Top"),
                                                 QT_TR_NOOP("Top edge of the box from the top of the reference page as it is shown, in millimeters (custom)"),
                                                 20.0, 0.0, maximumLength));
    definitions.push_back(Definition::createReal(tr, Helper::name(PARAMETER_WIDTH), QT_TR_NOOP("Width"), QT_TR_NOOP("Width of the box of the number in millimeters"),
                                                 DEFAULT_BOX_WIDTH_MM, MINIMUM_BOX_SIDE_MM, maximumLength));
    definitions.push_back(Definition::createReal(tr, Helper::name(PARAMETER_HEIGHT), QT_TR_NOOP("Height"), QT_TR_NOOP("Height of the box of the number in millimeters"),
                                                 DEFAULT_BOX_HEIGHT_MM, MINIMUM_BOX_SIDE_MM, maximumLength));
    definitions.push_back(Definition::createInteger(tr, Helper::name(PARAMETER_REFERENCE_PAGE), QT_TR_NOOP("Reference page"),
                                                    QT_TR_NOOP("The page of the preview, on which the custom box was placed (0 = the first page of the selection); the other pages keep its distance from the nearest corner"),
                                                    0, 0, PDFDocumentToolPageSelection::MAXIMUM_PAGE_NUMBER).setStored(false).setPanelOnly(true));
    definitions.push_back(Definition::createBool(tr, Helper::name(PARAMETER_MIRROR), QT_TR_NOOP("Mirror on even pages"),
                                                 QT_TR_NOOP("On the pages with an even page number the box is mirrored about the middle of the page and the left and right alignment swap"), false));
    definitions.push_back(Definition::createEnum(tr, Helper::name(PARAMETER_ALIGNMENT), QT_TR_NOOP("Alignment"), QT_TR_NOOP("The alignment of the number in its box"),
                                                 {
                                                     { QString::fromLatin1(ALIGNMENT_LEFT), QT_TR_NOOP("Left"), QT_TR_NOOP("The number starts at the left edge of the box") },
                                                     { QString::fromLatin1(ALIGNMENT_CENTER), QT_TR_NOOP("Center"), QT_TR_NOOP("The number is in the middle of the box") },
                                                     { QString::fromLatin1(ALIGNMENT_RIGHT), QT_TR_NOOP("Right"), QT_TR_NOOP("The number ends at the right edge of the box") },
                                                 },
                                                 QString::fromLatin1(ALIGNMENT_CENTER)));
    definitions.push_back(Definition::createString(tr, Helper::name(PARAMETER_FONT_FAMILY), QT_TR_NOOP("Font"),
                                                   QT_TR_NOOP("A font family of the system (empty = the default font of the system); a family, which is not installed, is replaced by a similar font"),
                                                   QString(), MAXIMUM_FAMILY_LENGTH));
    definitions.push_back(Definition::createReal(tr, Helper::name(PARAMETER_FONT_SIZE), QT_TR_NOOP("Size"), QT_TR_NOOP("The font size in points"),
                                                 DEFAULT_FONT_SIZE, MINIMUM_FONT_SIZE, MAXIMUM_FONT_SIZE));
    definitions.push_back(Definition::createColor(tr, Helper::name(PARAMETER_COLOR), QT_TR_NOOP("Color"), QT_TR_NOOP("The color of the numbers"), QColor(0, 0, 0)));
    return definitions;
}

std::vector<PDFDocumentToolParameterError> PDFDocumentToolPageNumbers::checkGivenParameters(const QVariantMap& given) const
{
    using Helper = PDFDocumentToolPageNumbersHelper;

    // A value of the other kind of position would be ignored
    std::vector<PDFDocumentToolParameterError> errors;
    const bool isCustom = given.value(Helper::name(PARAMETER_POSITION), QString::fromLatin1(POSITION_BOTTOM_CENTER)).toString() == QLatin1String(POSITION_CUSTOM);
    if (isCustom && given.contains(Helper::name(PARAMETER_DISTANCE)))
    {
        errors.push_back({ Helper::name(PARAMETER_DISTANCE), tr("distance is used only with a position other than custom. Leave it out, or choose a preset position.") });
    }
    for (const char* parameter : { PARAMETER_LEFT, PARAMETER_TOP })
    {
        if (!isCustom && given.contains(Helper::name(parameter)))
        {
            errors.push_back({ Helper::name(parameter), tr("%1 is used only with the position custom. Leave it out, or set position to custom.").arg(Helper::name(parameter)) });
        }
    }
    return errors;
}

std::vector<PDFDocumentToolParameterError> PDFDocumentToolPageNumbers::validate(const PDFDocumentToolContext& context, const QVariantMap& parameters) const
{
    using Helper = PDFDocumentToolPageNumbersHelper;

    std::vector<PDFDocumentToolParameterError> errors = PDFDocumentTool::validate(context, parameters);
    if (!errors.empty())
    {
        return errors;
    }

    const PDFDocument* document = context.getDocument();
    QString error;
    const std::vector<PDFInteger> pages = PDFDocumentToolGeometry::getPages(document, parameters, &error);
    if (pages.empty())
    {
        errors.push_back({ Helper::name(PARAMETER_PAGES), error });
    }

    const PDFDocumentToolPageNumberSettings settings = getSettings(parameters);
    const QString formatError = checkFormat(settings.format);
    if (!formatError.isEmpty())
    {
        errors.push_back({ Helper::name(PARAMETER_FORMAT), formatError });
    }

    const QString numbersError = checkNumbers(settings.style, settings.firstNumber, PDFInteger(pages.size()));
    if (!numbersError.isEmpty())
    {
        errors.push_back({ Helper::name(PARAMETER_FIRST_NUMBER), numbersError });
    }

    if (settings.isCustom() && !pages.empty())
    {
        const PDFPage* referencePage = document->getCatalog()->getPage(size_t(getReferencePage(document, parameters, pages)));
        const QString boxError = checkCustomBox(referencePage, settings.boxMM);
        if (!boxError.isEmpty())
        {
            errors.push_back({ Helper::name(PARAMETER_WIDTH), boxError });
        }
    }

    // The earliest honest place for a character no font can write (the write of the page would fail on it, contract 7)
    if (formatError.isEmpty())
    {
        const char32_t character = findCharacterWithoutFont(document, settings);
        if (character != 0)
        {
            const bool isInFormat = Helper::getFormatParts(settings.format).literal.find(character) != std::u32string::npos;
            errors.push_back({ Helper::name(isInFormat ? PARAMETER_FORMAT : PARAMETER_STYLE),
                               tr("No font of the system can write the character %1. Remove it from the format or choose another style.").arg(Helper::describeCharacter(character)) });
        }
    }
    return errors;
}

PDFDocumentToolResult PDFDocumentToolPageNumbers::execute(const PDFDocumentToolContext& context, const QVariantMap& parameters, const PDFOperationControl* control, PDFProgressSink* progress) const
{
    using Helper = PDFDocumentToolPageNumbersHelper;

    const PDFDocumentToolInputDocument& input = context.documents.front();
    const PDFDocument* document = input.document.data();
    const PDFCatalog* catalog = document->getCatalog();

    QString error;
    const std::vector<PDFInteger> pages = PDFDocumentToolGeometry::getPages(document, parameters, &error);
    if (pages.empty())
    {
        return PDFDocumentToolResult::createFailed(error);
    }

    const PDFDocumentToolPageNumberSettings settings = getSettings(parameters);
    for (const QString& settingsError : { checkFormat(settings.format), checkNumbers(settings.style, settings.firstNumber, PDFInteger(pages.size())) })
    {
        if (!settingsError.isEmpty())
        {
            return PDFDocumentToolResult::createFailed(settingsError);
        }
    }

    // A structure tree, which cannot be read (its root is no dictionary), refuses every artifact - MarkArtifact reads the
    // model. A pagination artifact needs no tree (ISO 32000-2, 14.8.2.2.2: it is marked content), but a number written
    // without the marking would be real content outside of the structure of a tagged document (14.8.2.2.1: the logical
    // structure encompasses all real content), against decision 3: one failure with the reason instead of a skipped
    // page for every page. An empty dictionary is a readable (empty) tree. Known limit: a reference to a missing or a
    // null object is refused too (the rule of the structure model, PDFContentStructureModel::read), although ISO
    // 32000-2, 7.3.10 makes it a document without tags
    const PDFDictionary* catalogDictionary = document->getStorage().getDictionaryFromObject(document->getTrailerDictionary()->get("Root"));
    if (catalogDictionary && !catalogDictionary->get("StructTreeRoot").isNull())
    {
        const PDFContentStructureModelPointer structure = PDFContentStructureModel::read(document, control);
        if (!structure)
        {
            return PDFDocumentToolResult::createStopped();
        }
        if (structure->isEmpty() && !structure->isComplete())
        {
            return PDFDocumentToolResult::createFailed(tr("The tags of the document cannot be read, so the numbers cannot be marked as page artifacts. No page was numbered."));
        }
    }

    const PDFPage* referencePage = catalog->getPage(size_t(getReferencePage(document, parameters, pages)));
    const QSizeF referenceSizeMM = referencePage ? PDFPageGeometry::getShownSizeMM(referencePage) : QSizeF();
    const PDFInteger total = PDFInteger(catalog->getPageCount());

    // One cap height for every page of the run (the middle of every number is the same, the preview draws by it too)
    const PDFReal capHeight = getCapHeight(settings.fontFamily);

    PDFContentAppender appender(input.document, context.cms);
    appender.setBatchPageCount(BATCH_PAGE_COUNT);
    appender.setOperationControl(control);

    PDFContentNewTextOptions options;
    options.font.family = settings.fontFamily;
    options.fillColor = Helper::getFillColor(settings.color);

    PDFContentAppenderPlacement artifact;
    artifact.tagging = PDFContentAppenderPlacement::Tagging::Artifact;
    artifact.artifactType = "Pagination";

    if (progress)
    {
        progress->start(pages.size(), ProgressStartupInfo());
    }

    // Bound of the work: one add per selected page (at most the pages of the document), in ascending order
    std::vector<PDFInteger> numberedPages;
    std::vector<PDFDocumentToolPageProblem> skippedPages;
    PDFInteger movedCount = 0;
    QString firstText;
    QString lastText;
    for (size_t i = 0; i < pages.size(); ++i)
    {
        if (PDFOperationControl::isOperationCanceled(control))
        {
            return PDFDocumentToolResult::createStopped();
        }

        // The number of a page is its position among the selected pages: a skipped page keeps its number
        const PDFInteger pageIndex = pages[i];
        PDFDocumentToolPageNumberPlacement placement = computePlacement(catalog->getPage(size_t(pageIndex)), pageIndex, settings,
                                                                        settings.firstNumber + PDFInteger(i), total, referenceSizeMM);
        placement.line.capHeight = capHeight;
        if (!placement.isValid)
        {
            // No visible size (computePlacement sets the size only for a page, which has one); else a place, which is
            // not finite - the validated parameters give none on a page of a finite size, the text stays for safety
            skippedPages.push_back({ pageIndex, placement.pageSizeMM.isEmpty() ? tr("The page has no visible area.") : tr("The place of the number cannot be computed.") });
        }
        else
        {
            options.fontSize = placement.fontSize;
            artifact.artifactSubtype = placement.artifactSubtype;
            QString addError;
            if (appender.addText(pageIndex, placement.anchor, placement.text, options, placement.line, artifact, &addError))
            {
                if (numberedPages.empty())
                {
                    firstText = placement.text;
                }
                lastText = placement.text;
                numberedPages.push_back(pageIndex);
                movedCount += placement.isMovedInside ? 1 : 0;
            }
            else if (appender.isFailed())
            {
                // A canceled load (no text) or a failed flush of a full batch: nothing of the run is written
                if (addError.isEmpty() || PDFOperationControl::isOperationCanceled(control))
                {
                    return PDFDocumentToolResult::createStopped();
                }
                return PDFDocumentToolResult::createFailed(tr("The page numbers were not added. %1").arg(addError));
            }
            else
            {
                skippedPages.push_back({ pageIndex, addError });
            }
        }

        if (progress)
        {
            progress->step();
        }
    }

    if (numberedPages.empty())
    {
        return PDFDocumentToolResult::createFailed(tr("No page was numbered. %1").arg(Helper::getReasons(skippedPages)));
    }

    PDFDocumentPointer output = appender.finish(&error);
    if (progress)
    {
        progress->finish();
    }
    if (!output)
    {
        if (error.isEmpty() || PDFOperationControl::isOperationCanceled(control))
        {
            return PDFDocumentToolResult::createStopped();
        }
        return PDFDocumentToolResult::createFailed(tr("The page numbers were not added. %1").arg(error));
    }

    // ISO 32000-2, 12.8.2.2, Table 257: no level of a certification allows a change of the content of a page - the
    // certification is removed and the result is only a copy (decision 5: as Edit Content)
    const PDFDocumentToolOutputTraits traits = getOutputTraits(parameters);
    const bool isCertificationRemoved = PDFDocMDPPermissions::isCertificationRemovedBy(document, traits);
    PDFInteger certificationSignaturesRemoved = 0;
    PDFDocument outputDocument = *output;
    output.reset();
    if (isCertificationRemoved)
    {
        outputDocument = PDFDocMDPPermissions::removeCertification(outputDocument, &certificationSignaturesRemoved);
    }

    PDFDocumentToolResult result;
    PDFDocumentToolOutputDocument changed;
    changed.kind = PDFDocumentToolOutputDocument::Kind::Changed;
    changed.inputIndex = 0;
    changed.document = PDFDocumentPointer(new PDFDocument(std::move(outputDocument)));
    changed.flags = PDFModifiedDocument::Reset;
    const QString baseName = QFileInfo(input.fileName).completeBaseName();
    changed.suggestedFileName = (baseName.isEmpty() ? QStringLiteral("document") : baseName) + QStringLiteral("_numbered.pdf");
    result.documents.push_back(std::move(changed));

    // The facts of the frame edit-page-numbers-done: Format, Position, Font (the texts as written, decision 2)
    const QString formatValue = numberedPages.size() == 1 ? firstText : tr("%1 ... %2", "the first and the last written number").arg(firstText, lastText);
    const QLocale locale;
    const QString boxSize = tr("%1 × %2 pt").arg(locale.toString(qRound64(settings.boxMM.width() * 72.0 / 25.4)), locale.toString(qRound64(settings.boxMM.height() * 72.0 / 25.4)));
    const QString family = settings.fontFamily.isEmpty() ? tr("Default font") : settings.fontFamily;
    result.facts.push_back({ QStringLiteral("format"), tr("Format"), formatValue });
    result.facts.push_back({ QStringLiteral("position"), tr("Position"), tr("%1 · %2").arg(Helper::getPositionTitle(settings.position), boxSize) });
    result.facts.push_back({ QStringLiteral("font"), tr("Font"), tr("%1 %2 pt, %3").arg(family, Helper::formatPoints(settings.fontSize), Helper::getColorName(settings.color)) });

    // A page, whose content cannot be changed, beside the successful result: the fact names the pages (the form of the
    // facts of Remove Pages and Rotate Pages), the reasons are in the list of the result (as Redact)
    std::vector<PDFInteger> skippedIndices;
    for (const PDFDocumentToolPageProblem& problem : skippedPages)
    {
        skippedIndices.push_back(problem.pageIndex);
    }
    if (!skippedPages.empty())
    {
        result.facts.push_back({ QStringLiteral("skipped"), tr("Skipped"), tr("%1 · %2").arg(PDFDocumentToolFormat::formatPageCount(qint64(skippedPages.size())), PDFDocumentPageOperations::formatPageNumbers(skippedIndices)) });
        result.renderingIssues = skippedPages;
    }
    if (movedCount > 0)
    {
        result.facts.push_back({ QStringLiteral("moved"), tr("Moved inside the page"), PDFDocumentToolFormat::formatPageCount(qint64(movedCount)) });
    }

    // A family the system does not have is replaced by a similar font and said (as Edit Content, contract 3)
    if (!settings.fontFamily.isEmpty() && !QFontDatabase::hasFamily(settings.fontFamily))
    {
        result.data.insert(QStringLiteral("fontNotInstalled"), settings.fontFamily);
        PDFDocumentToolStep step;
        step.text = tr("The font %1 is not installed; a similar font was used.").arg(settings.fontFamily);
        step.state = PDFDocumentToolStep::State::Warning;
        result.steps.push_back(std::move(step));
    }

    result.data.insert(QStringLiteral("numberedCount"), qint64(numberedPages.size()));
    result.data.insert(QStringLiteral("numberedPages"), Helper::getPageNumbers(numberedPages));
    result.data.insert(QStringLiteral("firstText"), firstText);
    result.data.insert(QStringLiteral("lastText"), lastText);
    result.data.insert(QStringLiteral("skippedPages"), Helper::getPageNumbers(skippedIndices));
    result.data.insert(QStringLiteral("movedCount"), qint64(movedCount));
    result.data.insert(QStringLiteral("signatureCount"), PDFForm::getSignatureCount(document));
    result.data.insert(QStringLiteral("signatureImpact"), QStringLiteral("incremental-save"));
    result.data.insert(QStringLiteral("certified"), isCertificationRemoved);
    if (isCertificationRemoved)
    {
        PDFDocMDPPermissions::addCertificationRemoved(&result, certificationSignaturesRemoved);
    }
    return result;
}

QVariantMap PDFDocumentToolPageNumbers::mapParameters(const QVariantMap& parameters, const PDFDocument* from, const PDFDocument* to) const
{
    using Helper = PDFDocumentToolPageNumbersHelper;

    if (!from || !to || from == to)
    {
        return parameters;
    }

    const std::vector<PDFInteger> pageMap = PDFDocumentToolPageSelection::mapPageIndices(from, to);
    QVariantMap mapped = parameters;
    Helper::mapSelection(&mapped, PARAMETER_PAGES, from, pageMap);

    // The reference page follows its page object, a page, which is gone, is none
    const PDFInteger reference = parameters.value(Helper::name(PARAMETER_REFERENCE_PAGE)).toLongLong();
    if (reference >= 1)
    {
        const PDFInteger mappedIndex = size_t(reference - 1) < pageMap.size() ? pageMap[size_t(reference - 1)] : -1;
        mapped.insert(Helper::name(PARAMETER_REFERENCE_PAGE), qint64(mappedIndex >= 0 ? mappedIndex + 1 : 0));
    }
    return mapped;
}

}   // namespace pdf
