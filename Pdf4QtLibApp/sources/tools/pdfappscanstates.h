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

#ifndef PDFAPPSCANSTATES_H
#define PDFAPPSCANSTATES_H

#include "pdfappglobal.h"
#include "pdfappscanworkspace.h"
#include "pdffluentwidgets.h"

#include <QCoreApplication>
#include <QPointer>
#include <QString>
#include <QWidget>

#include <array>
#include <vector>

class QBoxLayout;
class QProgressBar;
class QPushButton;

namespace pdf
{

class PDFIconBadge;

/// What the canvas of Scan to PDF shows (one at a time)
enum class PDFAppScanView
{
    Unavailable,
    Searching,
    NoScanner,
    Connecting,
    ScannerFailed,
    Ready,
    Scanning,
    Previewing,
    Stopping,
    Page,           ///< The current page with the bar of its commands
    Preview         ///< The preview of the glass with the frame of the area
};

/// What a button of a state or of a message does (PDFAppScanCanvas::execute)
enum class PDFAppScanAction
{
    None,
    Scan,
    TryAgain,       ///< The scan, which has ended early, once more: the same kind (a page, a replacement, a preview)
    ReloadDevices,
    ChooseScanner,  ///< The menu of the other scanners
    CloseMessage
};

/// The content of a state without a page (PDFAppScanStateView): a value
struct PDFAppScanStateContent
{
    enum class Tone
    {
        Accent,
        Danger,
        Neutral
    };

    /// One line of the advice ("Turn the scanner on and connect it")
    struct Advice
    {
        QString iconName;
        QString title;
        QString text;

        bool operator==(const Advice&) const = default;
    };

    Tone tone = Tone::Accent;
    QString iconName;
    QString title;
    QString text;
    bool isBusy = false;            ///< The moving line of a work without a percentage
    bool isCard = false;            ///< The icon and the texts stand on a card (the scanner works)
    std::vector<Advice> advices;    ///< At most PDFAppScanStateView::ADVICE_COUNT
    PDFAppScanAction action = PDFAppScanAction::None;
    QString actionText;
    QString actionShortText;        ///< In a canvas too narrow for actionText, empty = none
    QString actionIconName;
    bool isActionEnabled = false;
    QString hint;                   ///< Below the button

    bool operator==(const PDFAppScanStateContent&) const = default;
};

/// The message over the canvas (PDFAppScanMessageView): the last scan has ended early, the scanner is used in another
/// tab. A value; an empty title = no message.
struct PDFAppScanMessageContent
{
    bool isWarning = false;         ///< Nothing has failed (the scanner is busy)
    QString title;
    QString subtitle;
    QString text;
    PDFAppScanAction secondaryAction = PDFAppScanAction::None;
    QString secondaryText;
    QString secondaryShortText;     ///< In a canvas too narrow for secondaryText, empty = none
    PDFAppScanAction primaryAction = PDFAppScanAction::None;
    QString primaryText;
    QString primaryIconName;
    bool isPrimaryEnabled = true;

    bool isVisible() const { return !title.isEmpty(); }
    bool operator==(const PDFAppScanMessageContent&) const = default;
};

/// What the canvas needs to know of the workspace to decide what it shows: a value, so every state is tested without a
/// scanner and without a pixel. The decisions are here only.
///
/// THE ORDER: the work of the scanner; the preview; the current page; the state of the scanner. A tool with pages shows
/// its page also while the scanners are looked for or when none is there any more: the pages can be edited and made a
/// PDF without a scanner (the panel says what is with the scanner).
class PDF4QTLIBAPPSHARED_EXPORT PDFAppScanCanvasFacts
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppScanCanvasFacts)

public:
    PDFAppScanWorkspace::Phase phase = PDFAppScanWorkspace::Phase::Unavailable;
    PDFScannerError::Kind unavailability = PDFScannerError::Kind::NotAvailable;
    PDFScannerError::Kind searchError = PDFScannerError::Kind::None;
    PDFScannerError::Kind scannerError = PDFScannerError::Kind::None;
    PDFScannerError::Kind scanError = PDFScannerError::Kind::None;
    PDFScanSnapshot scan;
    bool isUsedElsewhere = false;
    bool isUsedElsewhereRead = false;       ///< The user has closed the message
    bool isPreviewShown = false;            ///< There is a preview of the chosen source and it is wanted
    bool canScan = false;
    bool hasOtherScanner = false;
    int pageCount = 0;
    QString deviceName;
    bool hasPreview = false;                ///< The chosen source can give a preview
    PDFScanSource source = PDFScanSource::Flatbed;
    PDFScanMode mode = PDFScanMode::Color;
    int resolution = 0;
    int sheetCount = 0;
    int scannedPageNumber = 0;              ///< The place in the list, which the running scan fills now
    bool isReplacement = false;             ///< ... of a page, which is there already
    bool canRefreshDevices = false;
    bool isLibraryAskedAgain = false;       ///< Try Again has not found the library either
    QString scanRefusal;                    ///< Why the settings cannot be scanned (PDFAppScanTexts::getScanRefusal)

    static PDFAppScanCanvasFacts create(const PDFAppScanWorkspace* workspace, bool isUsedElsewhereRead);

    PDFAppScanView getView() const;

    /// The content of a view without a page (an empty one for Page and Preview)
    PDFAppScanStateContent getStateContent() const;
    PDFAppScanMessageContent getMessageContent() const;

    /// "color", "grayscale", "black and white" inside of a sentence
    static QString getModeText(PDFScanMode mode);

private:
    PDFAppScanStateContent getUnavailableContent() const;
    PDFAppScanStateContent getNoScannerContent() const;
    PDFAppScanStateContent getScannerFailedContent() const;
    PDFAppScanStateContent getReadyContent() const;
    PDFAppScanStateContent getScanningContent() const;

    /// "The 3 scanned pages are kept.", empty without a page
    QString getKeptPagesText() const;
};

/// A state of the canvas without a page (the frames convert-scan, -searching, -no-device, -no-library, -unavailable,
/// -scanning, -not-responding): the icon, the title, the text, the moving line, the advice, one button and a hint in the
/// middle. Its parts are made once, a content only fills them. actionTriggered is emitted last.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppScanStateView : public QWidget
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    static constexpr int ADVICE_COUNT = 3;
    static constexpr int ICON_TILE = 44;
    static constexpr int ADVICE_WIDTH = 520;
    static constexpr int CARD_WIDTH = 378;
    static constexpr int TEXT_WIDTH = 680;
    static constexpr int BUSY_WIDTH = 260;

    explicit PDFAppScanStateView(QWidget* parent);
    virtual ~PDFAppScanStateView() override;

    const PDFAppScanStateContent& getContent() const { return m_content; }
    void setContent(const PDFAppScanStateContent& content);

    /// The width of the canvas: a narrow one has smaller margins (\p isNarrow) and the button is made to fit into it
    void setCanvasWidth(int width, bool isNarrow);

    /// The text of a button, which has only \p width pixels: with its icon, without it, the short text; one, which is
    /// too long also then, has the whole text as its tooltip
    static void fitButton(QPushButton* button, const QString& iconName, const QString& text, const QString& shortText, int width);

    QPushButton* getActionButton() const { return m_button.data(); }

Q_SIGNALS:
    void actionTriggered(pdf::PDFAppScanAction action);

private:
    struct AdviceRow
    {
        QPointer<QWidget> widget;
        QPointer<PDFIconBadge> icon;
        QPointer<PDFLabel> title;
        QPointer<PDFLabel> text;
    };

    void onButtonClicked();
    void updateButton();

    PDFAppScanStateContent m_content;
    int m_buttonWidth = TEXT_WIDTH;     ///< What the canvas leaves to the button
    QPointer<QWidget> m_card;
    QPointer<PDFIconBadge> m_icon;
    QPointer<PDFLabel> m_title;
    QPointer<PDFLabel> m_text;
    QPointer<QProgressBar> m_busyBar;
    QPointer<QWidget> m_adviceCard;
    std::array<AdviceRow, ADVICE_COUNT> m_advices;
    QPointer<QPushButton> m_button;
    QPointer<PDFLabel> m_hint;
};

/// The message over the canvas (the frames convert-scan-busy, -error, -needs-program): a card in the middle of a scrim,
/// which covers its parent and takes the mouse. No dialog: the message belongs to the page of the tool, so another tab is
/// not covered, and the toolbar and the panel (another scanner, other settings, Create PDF) stay usable.
/// In a narrow canvas, where both buttons do not fit into one row, they stand below each other, the Primary one first.
/// actionTriggered is emitted last.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppScanMessageView : public QWidget
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    static constexpr int CARD_WIDTH = 460;
    static constexpr int CARD_PADDING = 23;
    static constexpr int NARROW_CARD_WIDTH = 260;       ///< Below it the card has NARROW_CARD_PADDING
    static constexpr int NARROW_CARD_PADDING = 12;
    static constexpr int CARD_RADIUS = 16;

    explicit PDFAppScanMessageView(QWidget* parent);
    virtual ~PDFAppScanMessageView() override;

    const PDFAppScanMessageContent& getContent() const { return m_content; }
    void setContent(const PDFAppScanMessageContent& content);

    QPushButton* getPrimaryButton() const { return m_primaryButton.data(); }
    QPushButton* getSecondaryButton() const { return m_secondaryButton.data(); }
    QRect getCardRect() const;

Q_SIGNALS:
    void actionTriggered(pdf::PDFAppScanAction action);

protected:
    virtual void paintEvent(QPaintEvent* event) override;
    virtual void resizeEvent(QResizeEvent* event) override;
    virtual void mousePressEvent(QMouseEvent* event) override;
    virtual void mouseReleaseEvent(QMouseEvent* event) override;
    virtual void mouseDoubleClickEvent(QMouseEvent* event) override;
    virtual void wheelEvent(QWheelEvent* event) override;
    virtual void contextMenuEvent(QContextMenuEvent* event) override;

private:
    void onPrimaryClicked();
    void onSecondaryClicked();
    void placeCard();

    static constexpr int BUTTON_SPACING = 8;

    PDFAppScanMessageContent m_content;
    QPointer<QWidget> m_card;
    QPointer<PDFIconBadge> m_icon;
    QPointer<PDFLabel> m_title;
    QPointer<PDFLabel> m_subtitle;
    QPointer<PDFLabel> m_text;
    QPointer<QPushButton> m_secondaryButton;
    QPointer<QPushButton> m_primaryButton;
    QBoxLayout* m_buttonLayout = nullptr;       ///< In the layout of the card
};

}   // namespace pdf

#endif // PDFAPPSCANSTATES_H
