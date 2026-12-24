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

#ifndef PDFAPPTOOLPANELPARTS_H
#define PDFAPPTOOLPANELPARTS_H

#include "pdfappglobal.h"
#include "pdfappworkspace.h"

#include "pdfaccenthue.h"
#include "pdfcomponentbadges.h"
#include "pdffluentwidgets.h"

#include <QLayoutItem>
#include <QPointer>
#include <QProgressBar>
#include <QScrollArea>
#include <QWidget>

class QFontMetricsF;
class QVBoxLayout;

namespace pdf
{

/// The scroll bars of an area over the free padding of its content (the property overlayScrollBars), as long as the
/// content fits the width of the area. The padding of a wider content is cut at the edge: when too little of it is left,
/// the scroll bars get their own strip, they never cover content (owner 2026-12-24). A child of the area.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppScrollBarPlace : public QObject
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    /// \param area The area
    /// \param padding Free padding of its content at the trailing edge, at least REQUIRED_PADDING
    explicit PDFAppScrollBarPlace(QScrollArea* area, int padding);

    /// The scroll bar is 12 px wide, but it draws nothing in its outer 3 px
    static constexpr int REQUIRED_PADDING = 10;

private:
    void update();

    QScrollArea* m_area = nullptr;  ///< The parent
    int m_maximumExcess = 0;        ///< The content may be so much wider than the area
};

/// The item of a widget with a scroll bar of its own in a layout with a trailing padding of at least the extent of the
/// bar: the widget is wider than its cell by the bar, which so lies in the padding and the content ends with the cell
class PDF4QTLIBAPPSHARED_EXPORT PDFAppToolReachingItem : public QWidgetItem
{
public:
    explicit PDFAppToolReachingItem(QWidget* widget);

    virtual QSize sizeHint() const override;
    virtual QSize minimumSize() const override;
    virtual int heightForWidth(int width) const override;
    virtual void setGeometry(const QRect& rect) override;

private:
    static QSize getCellSize(const QSize& size);
};

/// Frame of the panels of a tool (sidebar-right 291:1177 and the panels of Rotate, Remove,
/// Links, Sanitize, Extract in the place of the sidebar): bg/sidebar with the line
/// border/default towards the canvas, the paddings of the frames (right 14 / 16 / 16 /
/// 16 + the border, left 14 / 10 / 12 / 10). A long content scrolls by a bar, which lies
/// in the trailing padding, so the content keeps its place, or beside a content wider
/// than the panel (PDFAppScrollBarPlace).
/// The content comes from the GUI of the tool; the shell replaces it after a change
/// of the language, the frame stays in the view.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppToolSidePanel : public QWidget
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    enum class Side
    {
        Left,
        Right
    };

    /// Padding of the right panel (section-Result 293:1354 at x 17 of 320, y 14, width 287)
    static constexpr int RIGHT_PADDING_LEADING = 17;    ///< Padding 16 + the border
    static constexpr int RIGHT_PADDING_TOP = 14;
    static constexpr int RIGHT_PADDING_TRAILING = 16;
    static constexpr int RIGHT_PADDING_BOTTOM = 16;

    /// Padding of the left panel (389:20177: x 10, width 279 of 300, gap 10)
    static constexpr int LEFT_PADDING_LEADING = 10;
    static constexpr int LEFT_PADDING_TOP = 14;
    static constexpr int LEFT_PADDING_TRAILING = 11;    ///< Padding 10 + the border
    static constexpr int LEFT_PADDING_BOTTOM = 12;

    /// Dynamic property (bool) of a content of the right panel with a scroll area of its own (the pinned tabs of
    /// Recognize Text): the content reaches into the trailing padding of the panel by the width of a scroll bar and
    /// keeps this width free at its trailing edge, so its scroll bar lies in the padding, too
    static constexpr const char* OWN_SCROLL_BAR = "toolPanelOwnScrollBar";

    /// \param side The side of the canvas
    /// \param spacing Gap of the items of the body
    /// \param parent Parent widget
    explicit PDFAppToolSidePanel(Side side, int spacing, QWidget* parent);
    virtual ~PDFAppToolSidePanel() override;

    Side getSide() const { return m_side; }

    /// Parent of the content and of the card of the progress
    QWidget* getContentParent() const { return m_body; }

    /// Layout of the body: the content, the card of the progress above it
    QVBoxLayout* getBodyLayout() const { return m_bodyLayout; }

    /// Scroll area of the panel
    QScrollArea* getScrollArea() const { return m_scrollArea; }

    /// Replaces the content (the old one is deleted later: it may be a sender);
    /// nullptr = an empty panel
    void setContent(QWidget* content);
    QWidget* getContent() const { return m_content.data(); }

protected:
    virtual void paintEvent(QPaintEvent* event) override;

private:
    Side m_side;
    QPointer<QScrollArea> m_scrollArea;
    QPointer<QWidget> m_body;
    QPointer<QVBoxLayout> m_bodyLayout;
    QPointer<QWidget> m_content;
};

/// Card of the progress of a tool (result-card 295:1792: 287 x 100, bg/surface,
/// radius 10, padding 12, gap 8): the title Semi Bold 15, the bar of 4 px, the step
/// Regular 12, the time left Regular 11. A missing step or time takes no place
/// (438:14093, 74 high).
class PDF4QTLIBAPPSHARED_EXPORT PDFAppToolProgressCard : public QFrame
{
    Q_OBJECT

private:
    using BaseClass = QFrame;

public:
    static constexpr int RADIUS = 10;
    static constexpr int PADDING = 13;  ///< Padding 12 + the border
    static constexpr int GAP = 8;

    explicit PDFAppToolProgressCard(QWidget* parent);
    virtual ~PDFAppToolProgressCard() override;

    /// \param percentage Progress 0 - 100
    /// \param title "Compressing… 37 %"
    /// \param stepText "Recompressing images · 152 of 412", may be empty
    /// \param timeText "About 40 seconds left", may be empty
    void setProgress(int percentage, const QString& title, const QString& stepText, const QString& timeText);

    PDFLabel* getTitleLabel() const { return m_title; }
    QProgressBar* getBar() const { return m_bar; }
    PDFLabel* getStepLabel() const { return m_step; }
    PDFLabel* getTimeLabel() const { return m_time; }

protected:
    virtual void paintEvent(QPaintEvent* event) override;

private:
    QPointer<PDFLabel> m_title;
    QPointer<QProgressBar> m_bar;
    QPointer<PDFLabel> m_step;
    QPointer<PDFLabel> m_time;
};

/// Callout of a panel of a tool (callout-blue 295:2156: the fill and the border of the
/// hue, radius 10, paddings 10 / 12 / 12 / 12, gap 8): the icon 16 of the hue, the title
/// Semi Bold 12 in lines of 16, the text Regular 12 text/secondary in lines of 17
class PDF4QTLIBAPPSHARED_EXPORT PDFAppToolCallout : public PDFTintedCard
{
    Q_OBJECT

private:
    using BaseClass = PDFTintedCard;

public:
    static constexpr int RADIUS = 10;
    static constexpr int PADDING_H = 13;        ///< Padding 12 + the border
    static constexpr int PADDING_TOP = 11;      ///< Padding 10 + the border
    static constexpr int PADDING_BOTTOM = 13;   ///< Padding 12 + the border
    static constexpr int GAP = 8;
    static constexpr int TEXT_LINE = 17;
    static constexpr int TITLE_LINE = 16;       ///< Lines of the title (295:2625, also two of them)

    /// \param hue Hue of the callout
    /// \param iconName Icon of the head
    /// \param title Title
    /// \param text Text, may be empty
    /// \param parent Parent widget
    explicit PDFAppToolCallout(PDFAccentHue hue, const QString& iconName, const QString& title, const QString& text, QWidget* parent);
    virtual ~PDFAppToolCallout() override;

    void setTexts(const QString& title, const QString& text);

    /// The callout of a narrow panel (Remove Hidden Data 438:12703, Remove External Links
    /// 438:15026, Merge 378:3015, Blank PDF 337:2215): radius 8, paddings 10 / 12 / 10 / 12,
    /// the head and the text 4 apart, the title in lines of 15, the text Regular 11 in lines of 13
    void setCompactStyle();

    static constexpr int COMPACT_RADIUS = 8;
    static constexpr int COMPACT_GAP = 4;
    static constexpr int COMPACT_TEXT_LINE = 13;
    static constexpr int COMPACT_TITLE_LINE = 15;       ///< Two lines of the title are 30 (337:2219)
    static constexpr int COMPACT_PADDING_BOTTOM = 11;   ///< Padding 10 + the border

    PDFLabel* getTitleLabel() const { return m_title; }
    PDFAppParagraph* getTextLabel() const { return m_text; }

    /// The layout of the callout, into which a tool adds its button (Try Smaller file 295:2182)
    QVBoxLayout* getBodyLayout() const { return m_layout; }

private:
    QPointer<QVBoxLayout> m_layout;
    QPointer<PDFLabel> m_title;
    QPointer<PDFAppParagraph> m_text;
};

/// Card of the sections of a panel (breakdown 293:1369: bg/surface, border/default,
/// radius 10, paddings 6 / 12 inside of the border)
class PDF4QTLIBAPPSHARED_EXPORT PDFAppToolCard : public PDFTintedCard
{
    Q_OBJECT

private:
    using BaseClass = PDFTintedCard;

public:
    static constexpr int RADIUS = 10;
    static constexpr int PADDING_H = 13;    ///< Padding 12 + the border
    static constexpr int PADDING_V = 7;     ///< Padding 6 + the border

    /// A field of a card: the label and the control 10 apart, the control 140 wide (339:3546
    /// Subtype, Compression; 341:7516 Compression, Quality; as Existing files of Output files)
    static constexpr int FIELD_GAP = 10;
    static constexpr int FIELD_WIDTH = 140;
    static constexpr int FIELD_ROW_GAP = 8;     ///< The rows of a card of fields (setFieldSpacing)

    explicit PDFAppToolCard(QWidget* parent);
    virtual ~PDFAppToolCard() override;

    QVBoxLayout* getBodyLayout() const { return m_layout; }

    /// A row of a field of a card: the label Regular 12 text/secondary (the accessible name of the
    /// control) and the control at the trailing edge; the row is the new parent of the control
    static QWidget* createFieldRow(const QString& label, QWidget* control, QWidget* parent);

    /// The spacing of a card of fields (339:3546 Image, Resolution; 341:7516 Image): padding 12 +
    /// the border, the rows 8 apart
    void setFieldSpacing();

private:
    QPointer<QVBoxLayout> m_layout;
};

/// Card of a measured size of a panel (result-card 293:1358: bg/surface, border/default,
/// radius 10, padding 12, gap 8): the size before Medium 15 text/tertiary, the arrow Medium
/// 15 text/muted, the size after Semi Bold 20 text/primary (gap 8), the bar of 4 px with
/// the share of the size after, the line of the saving Medium 12 - text/accent, without
/// the bar and in text/secondary, when nothing is saved (295:2263)
class PDF4QTLIBAPPSHARED_EXPORT PDFAppToolMeasuredCard : public PDFAppToolCard
{
    Q_OBJECT

private:
    using BaseClass = PDFAppToolCard;

public:
    static constexpr int PADDING = 13;  ///< Padding 12 + the border
    static constexpr int GAP = 8;

    explicit PDFAppToolMeasuredCard(QWidget* parent);
    virtual ~PDFAppToolMeasuredCard() override;

    /// \param before Text of the size before ("24.8 MB")
    /// \param after Text of the size after ("6.1 MB")
    /// \param afterPercentage Share of the size after in the bar, 0 - 100; -1 = nothing is saved
    /// \param savingText "75 % smaller · 18.7 MB saved"
    void setSizes(const QString& before, const QString& after, int afterPercentage, const QString& savingText);

    PDFLabel* getBeforeLabel() const { return m_before; }
    PDFLabel* getAfterLabel() const { return m_after; }
    QProgressBar* getBar() const { return m_bar; }
    PDFLabel* getSavingLabel() const { return m_saving; }

private:
    QPointer<PDFLabel> m_before;
    QPointer<PDFLabel> m_after;
    QPointer<QProgressBar> m_bar;
    QPointer<PDFLabel> m_saving;
};

/// Header of a whole panel (438:12686, 438:12810: "Hidden data" / "Found in Report.pdf"): the
/// title Semi Bold 14, 1 px below it the subtitle Regular 11 text/tertiary, 31 high
class PDF4QTLIBAPPSHARED_EXPORT PDFAppToolPanelHeader : public QWidget
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    static constexpr int TITLE_LINE = 17;
    static constexpr int SUBTITLE_LINE = 13;
    static constexpr int GAP = 1;

    explicit PDFAppToolPanelHeader(const QString& title, const QString& subtitle, QWidget* parent);
    virtual ~PDFAppToolPanelHeader() override;

    void setTexts(const QString& title, const QString& subtitle);

    PDFLabel* getTitleLabel() const { return m_title; }
    PDFLabel* getSubtitleLabel() const { return m_subtitle; }

private:
    QPointer<PDFLabel> m_title;
    QPointer<PDFLabel> m_subtitle;
};

/// Header of a section of a panel (header 293:1355): the title Semi Bold 13 and the
/// hint Regular 11 text/muted on one baseline, 8 px apart, 16 high
class PDF4QTLIBAPPSHARED_EXPORT PDFAppToolSectionHeader : public QWidget
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    static constexpr int HEIGHT = 16;
    static constexpr int GAP = 8;

    /// Height of a header of a list with its count (389:20403)
    static constexpr int COUNT_STYLE_HEIGHT = 22;

    explicit PDFAppToolSectionHeader(const QString& title, const QString& hint, QWidget* parent);
    virtual ~PDFAppToolSectionHeader() override;

    /// The hint is the count of a list at the trailing edge (389:20403)
    void setCountStyle();

    PDFLabel* getTitleLabel() const { return m_title; }
    PDFLabel* getHintLabel() const { return m_hint; }
    void setHint(const QString& hint);

    /// Puts a widget at the trailing edge of the header, the title takes the rest (the link
    /// Copy report 303:5371: the title and the link 8 apart, centered); the header owns it
    void addTrailingWidget(QWidget* widget);

    /// Puts a widget right after the title, GAP apart (the tag Optional of Details 434:4850: the title
    /// at 0, the tag at 52); the header grows to the height of the widget; the header owns it
    void addTitleWidget(QWidget* widget);

private:
    QPointer<PDFLabel> m_title;
    QPointer<PDFLabel> m_hint;
};

/// A chip over the canvas of a tool (the chips BEFORE / AFTER of Compress 293:1350, the chip
/// Lossless of Optimize Structure 302:4542): a pill icon/strong with Semi Bold 11 bg/surface and
/// an optional icon 14 at its leading side. The drawing is one function for the overlay of
/// Compress, which draws its chips into the canvas, and for this widget, which lies over the
/// canvas centered at the top (CHIP_TOP of the frames). The widget takes no mouse and no focus:
/// the wheel and the clicks reach the canvas below it. A child of the canvas area (the shell
/// deletes it, the canvas area when it dies first); it emits no signals.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppToolCanvasChip : public QWidget
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    static constexpr int HEIGHT = 24;           ///< chip-lossless 302:4542
    static constexpr int TOP = 36;              ///< Below the top of the canvas (126 of 90)
    static constexpr int FONT_SIZE = 11;
    static constexpr int ICON_SIZE = 14;
    static constexpr int ICON_GAP = 6;
    static constexpr int PADDING_LEADING = 10;  ///< With an icon; without it the padding is the same at both sides
    static constexpr int PADDING_TRAILING = 12;
    static constexpr int MARGIN = 8;            ///< Distance from the edges of a narrow canvas, where the text is elided

    /// \param canvasArea The canvas area, the parent
    explicit PDFAppToolCanvasChip(QWidget* canvasArea);
    virtual ~PDFAppToolCanvasChip() override;

    /// The text and the icon of the chip; an empty text hides the chip
    void setChip(const QString& text, const QString& iconName);
    const QString& getText() const { return m_text; }
    const QString& getIconName() const { return m_iconName; }

    /// Width of a chip of the text: \p padding at each side, or the paddings of a chip with an icon
    static int getChipWidth(const QString& text, const QString& iconName, int padding);

    /// Draws a chip into its rectangle, in the direction (the icon at the leading side); the text
    /// is elided to the room of the chip
    static void paintChip(QPainter* painter, const QRect& rect, const QString& text, const QString& iconName, int padding, Qt::LayoutDirection direction);

protected:
    virtual bool eventFilter(QObject* watched, QEvent* event) override;
    virtual void paintEvent(QPaintEvent* event) override;
    virtual void changeEvent(QEvent* event) override;

private:
    static QString elideText(const QFontMetricsF& metrics, const QString& text, int room);
    void updatePlacement();
    void onThemeChanged();

    QPointer<QWidget> m_canvasArea;
    QString m_text;
    QString m_iconName;
};

class PDFAppToolModeLayout;

/// The caption of the shown page over the canvas of a tool, which shows the pages of the document
/// (preview-bar 437:10607 of Redact Content, 438:14940 of Remove External Links): "Page 12" Semi Bold
/// 13 text/primary in a bar of 36 at 20, 20 of the canvas area, at its leading side. While it lives,
/// the canvas widget lies below the band of the caption (TOP_INSET, the pages of 1599:48898 start at 64
/// of the canvas; PDFAppToolModeLayout::setCanvasTopInset): no page is under the caption at any zoom
/// and scroll position (owner 2026-11-18 - in the dark theme the text was white on the white page).
/// The one caption of all such tools.
///
/// Ownership: a child of the canvas area, deleted by the overlay of its tool (or by the canvas area,
/// when it dies first); the band goes with the last caption of the area. It takes no mouse and no
/// focus and emits no signals.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppToolPageCaption : public QWidget
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    static constexpr int OFFSET = 20;       ///< preview-bar at 20, 20 of the canvas
    static constexpr int HEIGHT = 36;
    static constexpr int TOP_INSET = 64;    ///< The pages start below it (page-view 1599:49014 at y 64)

    /// \param canvasArea The canvas area, the parent
    explicit PDFAppToolPageCaption(QWidget* canvasArea);
    virtual ~PDFAppToolPageCaption() override;

    /// The text ("Page 12"), empty hides the caption
    void setText(const QString& text);
    QString getText() const;

    PDFLabel* getLabel() const { return m_label.data(); }

protected:
    virtual bool eventFilter(QObject* watched, QEvent* event) override;
    virtual void changeEvent(QEvent* event) override;

private:
    void updatePlacement();

    QPointer<QWidget> m_canvasArea;
    QPointer<PDFLabel> m_label;
    QPointer<PDFAppToolModeLayout> m_modeLayout;    ///< The layout of the canvas area (its band)
};

}   // namespace pdf

#endif // PDFAPPTOOLPANELPARTS_H
