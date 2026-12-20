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

#include "pdfappocrwords.h"
#include "pdfapplocale.h"
#include "pdfappleaveflow.h"
#include "pdfappocrfeatures.h"
#include "pdfappocrpagemenu.h"
#include "pdfappocrreviewpart.h"
#include "pdfappocrsnippet.h"
#include "pdfappocrwordsmodes.h"
#include "pdfappocrworkspace.h"
#include "pdfapptoolhost.h"
#include "pdfdocument.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrenvironment.h"
#include "pdfpage.h"
#include "pdfocrpagepass.h"
#include "pdfocrreviewedits.h"
#include "pdfocrsession.h"
#include "pdfpainterutils.h"
#include "pdfstylepainter.h"
#include "pdfthemecolors.h"
#include "pdfthemeiconengine.h"

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QDialog>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLayout>
#include <QLineF>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPolygonF>
#include <QStyle>
#include <QVBoxLayout>

#include <cmath>
#include <limits>

namespace pdf
{

/// The pure functions of the words of the canvas
class PDFAppOcrWordsHelper
{
public:
    PDFAppOcrWordsHelper() = delete;

    /// The properties of a menu item (the command and its target)
    static constexpr const char* COMMAND_PROPERTY = "ocrWordsCommand";
    static constexpr const char* PAGE_PROPERTY = "ocrWordsPage";
    static constexpr const char* WORD_PROPERTY = "ocrWordsWord";

    /// The distance of the point from the segment
    static qreal getSegmentDistance(const QPointF& a, const QPointF& b, const QPointF& point)
    {
        const QPointF ab = b - a;
        const qreal lengthSquared = QPointF::dotProduct(ab, ab);
        const qreal t = lengthSquared > 0.0 ? qBound<qreal>(0.0, QPointF::dotProduct(point - a, ab) / lengthSquared, 1.0) : 0.0;
        return QLineF(a + ab * t, point).length();
    }

    /// The score of the word as a whole number of 0 - 100
    static QString getScoreText(const PDFOCRConfidence& confidence)
    {
        return PDFAppLocale::formatNumber(qRound(qBound(0.0, *confidence.normalized, 100.0)));
    }

    /// A key is the key without other modifiers than \p modifiers (the keypad is ignored)
    static bool isKey(const QKeyEvent* event, int key, Qt::KeyboardModifiers modifiers)
    {
        return event->key() == key && (event->modifiers() & ~Qt::KeypadModifier) == modifiers;
    }

    static bool isEnter(const QKeyEvent* event, Qt::KeyboardModifiers modifiers)
    {
        return isKey(event, Qt::Key_Return, modifiers) || isKey(event, Qt::Key_Enter, modifiers);
    }

    /// A button of a command: enabled by its guard; disabled, its tooltip and its description say why
    static void setGuard(QPushButton* button, const PDFOCRPartOutcome& guard, const QString& name, const QString& toolTip)
    {
        button->setEnabled(guard.isDone());
        const QString text = guard.isDone() ? toolTip : PDFAppOcrWordTexts::getUnavailableText(name, guard.reason);
        button->setToolTip(text);
        button->setAccessibleDescription(guard.isDone() ? QString() : text);
    }
};

// -------------------------------------------------------------------------
// PDFAppOcrWordTexts
// -------------------------------------------------------------------------

QString PDFAppOcrWordTexts::getConfidenceText(const PDFOCRWord& word)
{
    // Frame convert-ocr-review-popup: the line of the confidence of the popup
    if (word.reviewState == PDFOCRReviewState::Modified)
    {
        return word.confidence.isAvailable() ? tr("Manually corrected · original confidence %1/100").arg(PDFAppOcrWordsHelper::getScoreText(word.confidence))
                                             : tr("Manually corrected");
    }

    if (!word.confidence.isAvailable())
    {
        return tr("Confidence is not available");
    }

    QString text;
    const QString score = PDFAppOcrWordsHelper::getScoreText(word.confidence);
    switch (word.confidence.level)
    {
        case PDFOCRConfidenceLevel::Line:
            text = tr("%1/100 · score of the whole line").arg(score);
            break;

        case PDFOCRConfidenceLevel::Block:
            text = tr("%1/100 · score of the whole block").arg(score);
            break;

        case PDFOCRConfidenceLevel::Page:
            text = tr("%1/100 · score of the whole page").arg(score);
            break;

        case PDFOCRConfidenceLevel::Unknown:
        case PDFOCRConfidenceLevel::Symbol:
        case PDFOCRConfidenceLevel::Word:
            text = tr("%1/100 · engine score").arg(score);
            break;
    }

    if (word.inDictionary.has_value())
    {
        text = *word.inDictionary ? tr("%1 · in dictionary").arg(text) : tr("%1 · not in dictionary").arg(text);
    }
    return text;
}

QString PDFAppOcrWordTexts::getStateText(const PDFOCRWord& word, const PDFOCRReviewCriteria& criteria)
{
    switch (word.reviewState)
    {
        case PDFOCRReviewState::Discarded:
            return tr("Not text");

        case PDFOCRReviewState::Modified:
            return tr("Corrected");

        case PDFOCRReviewState::Confirmed:
            return tr("Confirmed");

        case PDFOCRReviewState::Unreviewed:
            break;
    }
    return PDFOCRReviewCursor::isToReview(word, criteria) ? tr("To review") : tr("Not reviewed");
}

QString PDFAppOcrWordTexts::getRecognizedAsText(const QString& recognizedText)
{
    return recognizedText.isEmpty() ? QString() : tr("· recognized as “%1”").arg(recognizedText);
}

QString PDFAppOcrWordTexts::getSaveHint(const QString& typedText)
{
    return tr("Enter saves “%1” as Corrected and goes to the next word to review.").arg(typedText);
}

QString PDFAppOcrWordTexts::getUnavailableText(const QString& name, const QString& reason)
{
    // "Restore Original – not available: the word is not corrected"
    QString text = reason.trimmed();
    if (text.endsWith(QChar('.')))
    {
        text.chop(1);
    }
    if (!text.isEmpty())
    {
        text[0] = text.at(0).toLower();
    }
    return tr("%1 – not available: %2").arg(name, text);
}

QString PDFAppOcrWordTexts::getConfirmText()
{
    return tr("Confirm");
}

QString PDFAppOcrWordTexts::getConfirmToolTip()
{
    return tr("Confirm (Enter)");
}

QString PDFAppOcrWordTexts::getNotTextText()
{
    return tr("Not Text");
}

QString PDFAppOcrWordTexts::getNotTextToolTip()
{
    return tr("Not Text (Ctrl+Delete)");
}

QString PDFAppOcrWordTexts::getRestoreText()
{
    return tr("Restore Original");
}

QString PDFAppOcrWordTexts::getMoreInPanelText()
{
    return tr("More in Panel");
}

QString PDFAppOcrWordTexts::getMoreInPanelToolTip()
{
    return tr("More in Panel – the word in the Review panel: line, box, merge, split, delete");
}

QString PDFAppOcrWordTexts::getEditBoxText()
{
    return tr("Edit box");
}

QString PDFAppOcrWordTexts::getInsertWordText()
{
    return tr("Insert word after…");
}

QString PDFAppOcrWordTexts::getAddTextLineText()
{
    return tr("Add text line…");
}

QString PDFAppOcrWordTexts::getEditBoxHint(const QString& wordText)
{
    return tr("Edit box: move or resize the box of the word “%1”").arg(wordText);
}

QString PDFAppOcrWordTexts::getEditBoxHelp()
{
    return tr("Drag the box or its corners. Enter confirms, Esc cancels.");
}

QString PDFAppOcrWordTexts::getTextLineHint()
{
    return tr("Add text line: drag a rectangle around the missing line");
}

QString PDFAppOcrWordTexts::getTextLineHelp()
{
    return tr("Drag a rectangle around the missing line. Esc cancels.");
}

QString PDFAppOcrWordTexts::getWordGoneText()
{
    return tr("The word is not on the page any more.");
}

QString PDFAppOcrWordTexts::getOutsideOfPageText()
{
    return tr("The area lies outside of the page.");
}

// -------------------------------------------------------------------------
// PDFAppOcrWordField
// -------------------------------------------------------------------------

PDFAppOcrWordField::PDFAppOcrWordField(QWidget* parent) :
    BaseClass(parent)
{
    setObjectName(QStringLiteral("ocrWordPopupField"));
    setMaxLength(PDFOCRValidator::MaximumTextLength);
    setDragEnabled(false);
}

PDFAppOcrWordField::~PDFAppOcrWordField() = default;

void PDFAppOcrWordField::setCopyAllowed(bool isAllowed)
{
    m_isCopyAllowed = isAllowed;

    // Decision D: the recognized text is never dragged out without CopyContent
    setDragEnabled(isAllowed);
}

void PDFAppOcrWordField::keyPressEvent(QKeyEvent* event)
{
    // Without CopyContent Copy and Cut do nothing (Cut keeps the selection: nothing seems taken)
    if (!m_isCopyAllowed && (event->matches(QKeySequence::Copy) || event->matches(QKeySequence::Cut)))
    {
        event->accept();
        return;
    }

    // A key may emit a signal, whose slot closes the popup
    QPointer<PDFAppOcrWordField> guard(this);
    BaseClass::keyPressEvent(event);
    if (guard)
    {
        releaseSelectionClipboard();
    }
}

void PDFAppOcrWordField::mousePressEvent(QMouseEvent* event)
{
    // The drag of the selection stays off without CopyContent, also when someone has enabled it
    if (!m_isCopyAllowed && dragEnabled())
    {
        setDragEnabled(false);
    }
    BaseClass::mousePressEvent(event);
}

void PDFAppOcrWordField::mouseReleaseEvent(QMouseEvent* event)
{
    QPointer<PDFAppOcrWordField> guard(this);
    BaseClass::mouseReleaseEvent(event);
    if (guard)
    {
        releaseSelectionClipboard();
    }
}

void PDFAppOcrWordField::contextMenuEvent(QContextMenuEvent* event)
{
    if (m_isCopyAllowed)
    {
        BaseClass::contextMenuEvent(event);
        return;
    }

    // The standard menu of the field without Cut and Copy (an explicitly disabled action ignores a
    // trigger by the code too); deleted when it is closed, no nested event loop
    QMenu* menu = createStandardContextMenu();
    if (!menu)
    {
        return;
    }
    for (QAction* action : menu->actions())
    {
        if (action->objectName() == QLatin1String("edit-cut") || action->objectName() == QLatin1String("edit-copy"))
        {
            action->setEnabled(false);
        }
    }
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->popup(event->globalPos());
}

void PDFAppOcrWordField::releaseSelectionClipboard()
{
    if (m_isCopyAllowed)
    {
        return;
    }

    // QLineEdit puts the selection into the selection clipboard (X11, Wayland) after a key and a
    // release of the mouse; it is taken back before another application can read it
    QClipboard* clipboard = QGuiApplication::clipboard();
    const QString selection = selectedText();
    if (clipboard && clipboard->supportsSelection() && !selection.isEmpty() && clipboard->ownsSelection() &&
        clipboard->text(QClipboard::Selection) == selection)
    {
        clipboard->clear(QClipboard::Selection);
    }
}

// -------------------------------------------------------------------------
// PDFAppOcrWordPopup
// -------------------------------------------------------------------------

PDFAppOcrWordPopup::PDFAppOcrWordPopup(PDFAppOcrCanvasWords* words, QWidget* view) :
    BaseClass(view),
    m_words(words)
{
    setObjectName(QStringLiteral("ocrWordPopup"));
    setAttribute(Qt::WA_NoMousePropagation, true);
    setFocusPolicy(Qt::ClickFocus);
    hide();

    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->setContentsMargins(PADDING, PADDING, PADDING, PADDING);
    layout->setSpacing(GAP);

    // The field of the text (frame: Focus, the whole text selected)
    PDFAppOcrWordField* field = new PDFAppOcrWordField(this);
    field->installEventFilter(this);
    connect(field, &QLineEdit::textEdited, this, &PDFAppOcrWordPopup::onTextEdited);
    layout->addWidget(field);
    m_field = field;

    // "61/100 · engine score · not in dictionary"
    m_confidenceLabel = new PDFLabel(QString(), PDFThemeFonts::Role::Small, PDFThemeColors::TextMuted, this);
    m_confidenceLabel->setObjectName(QStringLiteral("ocrWordPopupConfidence"));
    m_confidenceLabel->setTextFormat(Qt::PlainText);
    m_confidenceLabel->setWordWrap(true);
    layout->addWidget(m_confidenceLabel);

    // "State" + "To review"
    QHBoxLayout* stateLayout = new QHBoxLayout();
    stateLayout->setContentsMargins(0, 0, 0, 0);
    stateLayout->setSpacing(6);
    m_stateCaption = new PDFLabel(QString(), PDFThemeFonts::Role::Small, PDFThemeColors::TextMuted, this);
    m_stateCaption->setTextFormat(Qt::PlainText);
    m_stateLabel = new PDFLabel(QString(), PDFThemeFonts::Role::Small, PDFThemeColors::TextPrimary, this);
    m_stateLabel->setObjectName(QStringLiteral("ocrWordPopupState"));
    m_stateLabel->setTextFormat(Qt::PlainText);
    stateLayout->addWidget(m_stateCaption);
    stateLayout->addWidget(m_stateLabel, 1);
    layout->addLayout(stateLayout);

    // The hint of a typed text, or the reason of a refusal
    m_hintLabel = new PDFLabel(QString(), PDFThemeFonts::Role::Small, PDFThemeColors::TextMuted, this);
    m_hintLabel->setObjectName(QStringLiteral("ocrWordPopupHint"));
    m_hintLabel->setTextFormat(Qt::PlainText);
    m_hintLabel->setWordWrap(true);
    m_hintLabel->hide();
    layout->addWidget(m_hintLabel);

    // Confirm, Not Text, Restore Original (Secondary)
    QHBoxLayout* buttonLayout = new QHBoxLayout();
    buttonLayout->setContentsMargins(0, 0, 0, 0);
    buttonLayout->setSpacing(GAP);
    m_confirmButton = new QPushButton(this);
    m_confirmButton->setObjectName(QStringLiteral("ocrWordPopupConfirm"));
    m_confirmButton->setIcon(PDFThemeIcons::getIcon(QStringLiteral("check")));
    m_confirmButton->setAutoDefault(false);
    m_notTextButton = new QPushButton(this);
    m_notTextButton->setObjectName(QStringLiteral("ocrWordPopupNotText"));
    m_notTextButton->setAutoDefault(false);
    m_restoreButton = new QPushButton(this);
    m_restoreButton->setObjectName(QStringLiteral("ocrWordPopupRestore"));
    m_restoreButton->setIcon(PDFThemeIcons::getIcon(QStringLiteral("restore-original")));
    m_restoreButton->setAutoDefault(false);
    connect(m_confirmButton.data(), &QPushButton::clicked, this, &PDFAppOcrWordPopup::onConfirmClicked);
    connect(m_notTextButton.data(), &QPushButton::clicked, this, &PDFAppOcrWordPopup::onNotTextClicked);
    connect(m_restoreButton.data(), &QPushButton::clicked, this, &PDFAppOcrWordPopup::onRestoreClicked);
    // The buttons keep their whole labels: the popup grows beyond its width of the frame rather than eliding them
    for (QPushButton* button : { m_confirmButton.data(), m_notTextButton.data(), m_restoreButton.data() })
    {
        button->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Fixed);
        buttonLayout->addWidget(button);
    }
    buttonLayout->addStretch(1);
    layout->addLayout(buttonLayout);

    // The link More in Panel
    m_moreInPanelLink = new PDFTextLink(this);
    m_moreInPanelLink->setObjectName(QStringLiteral("ocrWordPopupMore"));
    connect(m_moreInPanelLink.data(), &PDFTextLink::clicked, this, &PDFAppOcrWordPopup::onMoreInPanelClicked);
    QHBoxLayout* linkLayout = new QHBoxLayout();
    linkLayout->setContentsMargins(0, 0, 0, 0);
    linkLayout->addWidget(m_moreInPanelLink);
    linkLayout->addStretch(1);
    layout->addLayout(linkLayout);

    setMinimumWidth(POPUP_WIDTH);
    updateTexts();
}

PDFAppOcrWordPopup::~PDFAppOcrWordPopup() = default;

bool PDFAppOcrWordPopup::showWord()
{
    PDFAppOcrCanvasWords* words = m_words.data();
    PDFAppOcrCanvasPart* canvas = words ? words->getCanvas() : nullptr;
    const PDFOCRReviewCursor* cursor = words ? words->getCursor() : nullptr;
    const PDFOCRPageResult* result = canvas ? canvas->getShownResult() : nullptr;
    if (!cursor || !result || PDFDeferredDeletion::isRetired(this))
    {
        return false;
    }

    const PDFOCRReviewWord current = cursor->getCurrentWord();
    const PDFOCRWord* word = current.isValid() && current.pageIndex == result->pageIndex ? result->findWord(current.wordId) : nullptr;
    if (!word)
    {
        return false;
    }

    // A new word: its text in the field, all of it selected (frame convert-ocr-review-popup); the field
    // takes the focus when the popup opens or had it - a word chosen in the panel leaves the focus there
    const bool wasVisible = isVisible();
    const bool hadFocus = isAncestorOf(QApplication::focusWidget());
    const bool isNewWord = !(current == m_word) || !wasVisible;
    QString droppedText;
    if (isNewWord && wasVisible && !words->isConsumingText())
    {
        // The rule of a typed text (R11b-3): a text typed for the old word and not saved is told, never dropped silently
        droppedText = getDroppedText();
    }
    m_word = current;
    if (isNewWord)
    {
        m_refusal.clear();
        m_field->setText(word->text);
        m_field->setModified(false);
        m_shownText = word->text;
    }

    refresh();
    show();
    raise();
    if (isNewWord)
    {
        m_field->selectAll();
        if (!wasVisible || hadFocus)
        {
            m_field->setFocus(Qt::OtherFocusReason);
        }
    }

    // The notice goes from the event loop (the host is foreign code)
    if (!droppedText.isEmpty())
    {
        words->noteDroppedText(droppedText);
    }
    return true;
}

QString PDFAppOcrWordPopup::getDroppedText() const
{
    // The notice of the panel for a typed text, which is not saved (PDFAppOcrReviewPart::getNotSavedText)
    const QString typedText = m_field ? m_field->text() : QString();
    if (!m_field || !m_field->isModified() || typedText == m_shownText || !m_word.isValid())
    {
        return QString();
    }
    return PDFAppOcrReviewPart::getNotSavedText(typedText, m_shownText);
}

void PDFAppOcrWordPopup::dropTypedText()
{
    if (m_field)
    {
        m_field->setModified(false);
    }
}

QAbstractButton* PDFAppOcrWordPopup::getFocusedButton() const
{
    // A button of the popup (Confirm, Not Text, Restore Original, the link More in Panel) with the keyboard focus
    QAbstractButton* button = qobject_cast<QAbstractButton*>(QApplication::focusWidget());
    return button && isAncestorOf(button) ? button : nullptr;
}

void PDFAppOcrWordPopup::refresh()
{
    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    updateTexts();
    updatePlacement();
}

void PDFAppOcrWordPopup::showRefusal(const QString& reason)
{
    m_refusal = reason;
    refresh();
}

bool PDFAppOcrWordPopup::event(QEvent* event)
{
    // The keys of the popup reach it before a shortcut of the window (Escape, Enter)
    if (event->type() == QEvent::ShortcutOverride && handleKey(static_cast<QKeyEvent*>(event), true))
    {
        event->accept();
        return true;
    }
    return BaseClass::event(event);
}

bool PDFAppOcrWordPopup::eventFilter(QObject* watched, QEvent* event)
{
    // The field takes Ctrl+Right and the editing keys itself: the keys of the popup come first
    if (watched == m_field.data())
    {
        if (event->type() == QEvent::ShortcutOverride && handleKey(static_cast<QKeyEvent*>(event), true))
        {
            event->accept();
            return true;
        }
        if (event->type() == QEvent::KeyPress && handleKey(static_cast<QKeyEvent*>(event), false))
        {
            return true;
        }
    }
    return BaseClass::eventFilter(watched, event);
}

void PDFAppOcrWordPopup::keyPressEvent(QKeyEvent* event)
{
    if (handleKey(event, false))
    {
        event->accept();
        return;
    }
    BaseClass::keyPressEvent(event);
}

bool PDFAppOcrWordPopup::handleKey(QKeyEvent* event, bool isOverride)
{
    using H = PDFAppOcrWordsHelper;

    // Frame convert-ocr-review-popup: Enter Confirm and Next · Shift+Enter Previous · Ctrl+Right Skip ·
    // Ctrl+Delete Not Text · Esc Close
    PDFOCRReviewCommand command = PDFOCRReviewCommand::ConfirmAndNext;
    bool isClose = false;
    if (H::isEnter(event, Qt::NoModifier))
    {
        command = PDFOCRReviewCommand::ConfirmAndNext;
    }
    else if (H::isEnter(event, Qt::ShiftModifier))
    {
        command = PDFOCRReviewCommand::Previous;
    }
    else if (H::isKey(event, Qt::Key_Right, Qt::ControlModifier))
    {
        command = PDFOCRReviewCommand::Skip;
    }
    else if (H::isKey(event, Qt::Key_Delete, Qt::ControlModifier))
    {
        command = PDFOCRReviewCommand::NotText;
    }
    else if (H::isKey(event, Qt::Key_Escape, Qt::NoModifier))
    {
        isClose = true;
    }
    else
    {
        return false;
    }

    // A plain Enter on a focused button of the popup is that button's (R11b-20): it clicks the button
    QAbstractButton* focusedButton = command == PDFOCRReviewCommand::ConfirmAndNext && !isClose ? getFocusedButton() : nullptr;

    PDFAppOcrCanvasWords* words = m_words.data();
    if (isOverride || !words || PDFDeferredDeletion::isRetired(this))
    {
        return true;
    }

    // The last calls: the command may move the popup or close it (from the event loop)
    if (focusedButton)
    {
        if (focusedButton->isEnabled())
        {
            focusedButton->click();
        }
        return true;
    }
    if (isClose)
    {
        // Esc drops a typed text on purpose (no notice)
        dropTypedText();
        words->closePopup();
        return true;
    }
    const QString typedText = m_field ? m_field->text() : QString();
    words->executeCommand(command, command == PDFOCRReviewCommand::ConfirmAndNext ? typedText : QString());
    return true;
}

void PDFAppOcrWordPopup::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);

    // The card of the popup: bg/surface with border/default, radius 8
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    const QRectF card(rect());
    const PDFStylePainter::Radii radii(RADIUS);
    PDFStylePainter::fill(&painter, card, radii, PDFThemeColors::BgSurface);
    PDFStylePainter::strokeInside(&painter, card, radii, PDFThemeColors::BorderDefault);
}

void PDFAppOcrWordPopup::changeEvent(QEvent* event)
{
    BaseClass::changeEvent(event);
    if (event->type() == QEvent::LanguageChange)
    {
        updateTexts();
    }
}

void PDFAppOcrWordPopup::onConfirmClicked()
{
    PDFAppOcrCanvasWords* words = m_words.data();
    if (words && !PDFDeferredDeletion::isRetired(this))
    {
        // The last call: the popup moves to the next word or closes
        words->executeCommand(PDFOCRReviewCommand::ConfirmAndNext, m_field ? m_field->text() : QString());
    }
}

void PDFAppOcrWordPopup::onNotTextClicked()
{
    PDFAppOcrCanvasWords* words = m_words.data();
    if (words && !PDFDeferredDeletion::isRetired(this))
    {
        words->executeCommand(PDFOCRReviewCommand::NotText, QString());
    }
}

void PDFAppOcrWordPopup::onRestoreClicked()
{
    PDFAppOcrCanvasWords* words = m_words.data();
    if (words && !PDFDeferredDeletion::isRetired(this))
    {
        // The recognized text comes back: the field shows it
        QPointer<PDFAppOcrWordPopup> self(this);
        const PDFOCRReviewCommandResult result = words->executeCommand(PDFOCRReviewCommand::RestoreOriginal, QString());
        if (self && result.isEdited && m_field)
        {
            const PDFAppOcrCanvasPart* canvas = words->getCanvas();
            const PDFOCRPageResult* page = canvas ? canvas->getShownResult() : nullptr;
            const PDFOCRWord* word = page && page->pageIndex == m_word.pageIndex ? page->findWord(m_word.wordId) : nullptr;
            if (word)
            {
                m_field->setText(word->text);
                m_field->selectAll();
                refresh();
            }
        }
    }
}

void PDFAppOcrWordPopup::onMoreInPanelClicked()
{
    PDFAppOcrCanvasWords* words = m_words.data();
    if (words && !PDFDeferredDeletion::isRetired(this))
    {
        // The last call: the popup closes (from the event loop), the part asks for the panel
        words->requestPanel();
    }
}

void PDFAppOcrWordPopup::onTextEdited()
{
    // A typed text clears an old refusal and gets its hint (frame convert-ocr-review-popup-edited)
    m_refusal.clear();
    refresh();
}

void PDFAppOcrWordPopup::updateTexts()
{
    m_stateCaption->setText(tr("State"));
    m_confirmButton->setText(PDFAppOcrWordTexts::getConfirmText());
    m_notTextButton->setText(PDFAppOcrWordTexts::getNotTextText());
    m_restoreButton->setText(PDFAppOcrWordTexts::getRestoreText());
    m_moreInPanelLink->setText(PDFAppOcrWordTexts::getMoreInPanelText());
    m_moreInPanelLink->setToolTip(PDFAppOcrWordTexts::getMoreInPanelToolTip());
    m_field->setAccessibleName(tr("Text of the word"));
    setAccessibleName(tr("Quick correction of the word"));

    PDFAppOcrCanvasWords* words = m_words.data();
    const PDFAppOcrCanvasPart* canvas = words ? words->getCanvas() : nullptr;
    const PDFOCRReviewCursor* cursor = words ? words->getCursor() : nullptr;
    const PDFOCRDocumentState* state = words ? words->getState() : nullptr;
    const PDFOCRPageResult* result = canvas ? canvas->getShownResult() : nullptr;
    const PDFOCRWord* word = result && result->pageIndex == m_word.pageIndex ? result->findWord(m_word.wordId) : nullptr;
    const bool isCurrent = cursor && word && cursor->getCurrentWord() == m_word;
    if (!word || !state || !isCurrent)
    {
        // Nothing to show (the popup closes with the word)
        for (QPushButton* button : { m_confirmButton.data(), m_notTextButton.data(), m_restoreButton.data() })
        {
            button->setEnabled(false);
        }
        return;
    }

    // The confidence and the state of the word as the tree shows them
    const PDFOCRReviewCriteria& criteria = cursor->getCriteria();
    m_confidenceLabel->setText(PDFAppOcrWordTexts::getConfidenceText(*word));
    QString stateText = PDFAppOcrWordTexts::getStateText(*word, criteria);
    PDFThemeColors::Color stateColor = PDFThemeColors::TextMuted;
    switch (word->reviewState)
    {
        case PDFOCRReviewState::Modified:
        {
            stateColor = PDFThemeColors::AccentBlueIcon;
            const QString original = state->getSession()->getOriginalText(m_word.pageIndex, m_word.wordId);
            if (!original.isEmpty() && original != word->text)
            {
                stateText = tr("%1 %2").arg(stateText, PDFAppOcrWordTexts::getRecognizedAsText(original));
            }
            break;
        }

        case PDFOCRReviewState::Unreviewed:
            stateColor = PDFOCRReviewCursor::isToReview(*word, criteria) ? PDFThemeColors::AccentAmberIcon : PDFThemeColors::TextMuted;
            break;

        case PDFOCRReviewState::Confirmed:
        case PDFOCRReviewState::Discarded:
            break;
    }
    m_stateLabel->setText(stateText);
    m_stateLabel->setTextColor(stateColor);

    // The guards of the commands: a disabled button says why (its tooltip and its description)
    const PDFOCRPartOutcome confirmGuard = cursor->getCommandGuard(PDFOCRReviewCommand::ConfirmAndNext);
    const PDFOCRPartOutcome notTextGuard = cursor->getCommandGuard(PDFOCRReviewCommand::NotText);
    const PDFOCRPartOutcome restoreGuard = cursor->getCommandGuard(PDFOCRReviewCommand::RestoreOriginal);
    PDFAppOcrWordsHelper::setGuard(m_confirmButton.data(), confirmGuard, PDFAppOcrWordTexts::getConfirmText(), PDFAppOcrWordTexts::getConfirmToolTip());
    PDFAppOcrWordsHelper::setGuard(m_notTextButton.data(), notTextGuard, PDFAppOcrWordTexts::getNotTextText(), PDFAppOcrWordTexts::getNotTextToolTip());
    PDFAppOcrWordsHelper::setGuard(m_restoreButton.data(), restoreGuard, PDFAppOcrWordTexts::getRestoreText(), PDFAppOcrWordTexts::getRestoreText());
    m_field->setReadOnly(!confirmGuard.isDone());
    m_field->setCopyAllowed(PDFOCRReviewEdits(const_cast<PDFOCRDocumentState*>(state)).getCopyTextGuard().isDone());

    // The hint line: a refusal (its reason), the page cannot be edited (its reason), or the typed text
    QString hint;
    PDFThemeColors::Color hintColor = PDFThemeColors::TextMuted;
    const QString typedText = m_field->text().simplified();
    if (!m_refusal.isEmpty())
    {
        hint = m_refusal;
        hintColor = PDFThemeColors::TextDanger;
    }
    else if (!confirmGuard.isDone())
    {
        hint = confirmGuard.reason;
        hintColor = PDFThemeColors::TextDanger;
    }
    else if (!typedText.isEmpty() && typedText != word->text)
    {
        hint = PDFAppOcrWordTexts::getSaveHint(typedText);
    }
    m_hintLabel->setText(hint);
    m_hintLabel->setTextColor(hintColor);
    m_hintLabel->setVisible(!hint.isEmpty());
    setAccessibleDescription(tr("%1 · %2").arg(m_confidenceLabel->text(), stateText));
}

void PDFAppOcrWordPopup::updatePlacement()
{
    PDFAppOcrCanvasWords* words = m_words.data();
    const PDFAppOcrCanvasPart* canvas = words ? words->getCanvas() : nullptr;
    const PDFOCRPageResult* result = canvas ? canvas->getShownResult() : nullptr;
    const std::optional<QTransform> pageToView = canvas ? canvas->getLeadingPageToView() : std::nullopt;
    const PDFOCRWord* word = result && result->pageIndex == m_word.pageIndex ? result->findWord(m_word.wordId) : nullptr;
    if (!word || !pageToView || !word->quad.isValid())
    {
        return;
    }

    // Under the line of the word, at the leading edge of the word; above the line without room below
    const QRectF wordRect = pageToView->map(word->quad.toPolygon()).boundingRect();
    const PDFOCRLine* line = result->findLineOfWord(m_word.wordId);
    const QRectF lineRect = line && line->quad.isValid() ? pageToView->map(line->quad.toPolygon()).boundingRect() : wordRect;
    m_anchorRect = lineRect.united(wordRect);

    // The width of the frame (wider only for buttons, which would not fit), the height of the wrapped texts
    const QRect visible = canvas->getVisibleViewRect();
    QLayout* popupLayout = layout();
    const int width = qMax(POPUP_WIDTH, popupLayout ? popupLayout->minimumSize().width() : POPUP_WIDTH);
    const int height = popupLayout && popupLayout->hasHeightForWidth() ? popupLayout->totalHeightForWidth(width) : sizeHint().height();
    const QSize size(width, height);
    const bool isRightToLeft = layoutDirection() == Qt::RightToLeft;
    const qreal leading = isRightToLeft ? wordRect.right() - size.width() : wordRect.left();
    const int minimumX = visible.left() + EDGE_MARGIN;
    const int maximumX = qMax(minimumX, visible.right() - EDGE_MARGIN - size.width());
    const int x = qBound(minimumX, qRound(leading), maximumX);

    const int below = qRound(m_anchorRect.bottom()) + ANCHOR_GAP;
    const int above = qRound(m_anchorRect.top()) - ANCHOR_GAP - size.height();
    m_isAbove = below + size.height() > visible.bottom() - EDGE_MARGIN && above >= visible.top() + EDGE_MARGIN;
    move(x, m_isAbove ? above : below);
    resize(size);
}

// -------------------------------------------------------------------------
// PDFAppOcrWordHitProvider, PDFAppOcrHandleHitProvider
// -------------------------------------------------------------------------

PDFAppOcrWordHitProvider::PDFAppOcrWordHitProvider(PDFAppOcrCanvasWords* words) :
    m_words(words),
    m_arbiter(words ? words->getArbiter() : nullptr)
{

}

PDFAppOcrWordHitProvider::~PDFAppOcrWordHitProvider()
{
    // The rule of the two sides: the arbiter forgets the provider while it is there
    if (PDFAppOcrCanvasArbiter* arbiter = m_arbiter.data())
    {
        arbiter->removeHitProvider(this);
    }
}

PDFAppOcrCanvasHit PDFAppOcrWordHitProvider::hitTest(PDFInteger pageIndex, const QPointF& pagePoint) const
{
    return hitTestNear(pageIndex, pagePoint, 0.0);
}

PDFAppOcrCanvasHit PDFAppOcrWordHitProvider::hitTestNear(PDFInteger pageIndex, const QPointF& pagePoint, qreal tolerance) const
{
    return m_words->hitWord(pageIndex, pagePoint, tolerance);
}

void PDFAppOcrWordHitProvider::pointerPressed(const PDFAppOcrCanvasHit& hit)
{
    m_words->onPointerPressed(hit);
}

bool PDFAppOcrWordHitProvider::pressObject(const PDFAppOcrCanvasHit& hit, const PDFAppOcrCanvasPointer& pointer)
{
    return m_words->pressWord(hit, pointer);
}

void PDFAppOcrWordHitProvider::moveObject(const PDFAppOcrCanvasPointer& pointer)
{
    m_words->moveWord(pointer);
}

void PDFAppOcrWordHitProvider::releaseObject(const PDFAppOcrCanvasPointer& pointer)
{
    m_words->releaseWord(pointer);
}

void PDFAppOcrWordHitProvider::cancelPointer()
{
    m_words->cancelWordPress();
}

bool PDFAppOcrWordHitProvider::keyPress(QKeyEvent* event)
{
    return m_words->handleKey(event);
}

bool PDFAppOcrWordHitProvider::isKeyWanted(const QKeyEvent* event) const
{
    return m_words->isKeyWanted(event);
}

PDFAppOcrHandleHitProvider::PDFAppOcrHandleHitProvider(PDFAppOcrCanvasWords* words) :
    m_words(words),
    m_arbiter(words ? words->getArbiter() : nullptr)
{

}

PDFAppOcrHandleHitProvider::~PDFAppOcrHandleHitProvider()
{
    if (PDFAppOcrCanvasArbiter* arbiter = m_arbiter.data())
    {
        arbiter->removeHitProvider(this);
    }
}

PDFAppOcrCanvasHit PDFAppOcrHandleHitProvider::hitTest(PDFInteger pageIndex, const QPointF& pagePoint) const
{
    return hitTestNear(pageIndex, pagePoint, 0.0);
}

PDFAppOcrCanvasHit PDFAppOcrHandleHitProvider::hitTestNear(PDFInteger pageIndex, const QPointF& pagePoint, qreal tolerance) const
{
    return m_words->hitHandle(pageIndex, pagePoint, tolerance);
}

// -------------------------------------------------------------------------
// PDFAppOcrCanvasWords
// -------------------------------------------------------------------------

PDFAppOcrCanvasWords::PDFAppOcrCanvasWords(PDFAppOcrCanvasPart* canvas, PDFAppOcrWorkspace* workspace) :
    BaseClass(canvas),
    PDFRetirable(this),
    m_canvas(canvas),
    m_workspace(workspace)
{
    setObjectName(QStringLiteral("ocrCanvasWords"));

    if (workspace && !workspace->isShutDown())
    {
        m_arbiter = workspace->getArbiter();
        m_state = workspace->getState();
        m_cursor = workspace->getReviewCursor();
    }

    // The providers and the modes (they hold the arbiter themselves)
    m_wordProvider = std::make_unique<PDFAppOcrWordHitProvider>(this);
    m_handleProvider = std::make_unique<PDFAppOcrHandleHitProvider>(this);
    m_editBoxMode = std::make_unique<PDFAppOcrEditBoxMode>(this);
    m_textLineMode = std::make_unique<PDFAppOcrTextLineMode>(this);
    if (PDFAppOcrCanvasArbiter* arbiter = m_arbiter.data())
    {
        arbiter->setHitProvider(PDFAppOcrHitKind::Word, m_wordProvider.get());
        arbiter->setHitProvider(PDFAppOcrHitKind::Handle, m_handleProvider.get());
    }

    // The cursor, the workspace, the state and the canvas (an ancestor) are outside of the subtree
    if (PDFOCRReviewCursor* cursor = m_cursor.data())
    {
        PDFDeferredDeletion::connect(cursor, &PDFOCRReviewCursor::currentWordChanged, this, &PDFAppOcrCanvasWords::onCurrentWordChanged);
        PDFDeferredDeletion::connect(cursor, &PDFOCRReviewCursor::reviewChanged, this, &PDFAppOcrCanvasWords::onReviewChanged);
    }
    if (workspace)
    {
        PDFDeferredDeletion::connect(workspace, &PDFAppOcrWorkspace::currentPageChanged, this, &PDFAppOcrCanvasWords::onCurrentPageChanged);
    }
    if (PDFOCRDocumentState* state = m_state.data())
    {
        PDFDeferredDeletion::connect(state, &PDFOCRDocumentState::revisionChanged, this, &PDFAppOcrCanvasWords::onRevisionChanged);
    }
    if (canvas)
    {
        PDFDeferredDeletion::connect(canvas, &PDFAppOcrCanvasPart::zoomChanged, this, &PDFAppOcrCanvasWords::onCanvasZoomChanged);

        // The snippet of the dialog Add text line is cut from the images the canvas has (B7); the images are children
        // of the canvas, an ancestor of this part
        m_textLineSnippets = new PDFOCRCanvasSnippets(this);
        connect(m_textLineSnippets, &PDFOCRCanvasSnippets::snippetReady, this, &PDFAppOcrCanvasWords::onTextLineSnippetReady);
        for (const PDFOCRCanvasImageRequest::Kind kind : { PDFOCRCanvasImageRequest::Kind::Original, PDFOCRCanvasImageRequest::Kind::Working })
        {
            if (PDFOCRCanvasImages* images = canvas->getImages(kind))
            {
                PDFDeferredDeletion::connect(images, &PDFOCRCanvasImages::imageReady, this, &PDFAppOcrCanvasWords::onCanvasImageReady);
            }
        }
    }
}

QDialog* PDFAppOcrCanvasWords::getDialog() const
{
    return m_dialog.data();
}

QRectF PDFAppOcrCanvasWords::getPageBounds(PDFInteger pageIndex) const
{
    const PDFOCRDocumentState* state = getState();
    const PDFOCRRevisionEnvironment* environment = state ? state->getEnvironment().get() : nullptr;
    const PDFDocument* document = environment ? environment->getDocument() : nullptr;
    const PDFPage* page = document && pageIndex >= 0 ? document->getCatalog()->getPage(size_t(pageIndex)) : nullptr;
    return page ? page->getCropBox() : QRectF();
}

void PDFAppOcrCanvasWords::onCanvasImageReady()
{
    // An image of the canvas came: the snippet of the open dialog may be cut from it now
    const PDFAppOcrCanvasPart* canvas = m_canvas.data();
    if (!canvas || !m_textLineSnippets || PDFDeferredDeletion::isRetired(this) || !m_textLineSnippets->getPendingRequest())
    {
        return;
    }

    for (const PDFOCRCanvasImageRequest::Kind kind : { PDFOCRCanvasImageRequest::Kind::Original, PDFOCRCanvasImageRequest::Kind::Working })
    {
        const PDFOCRCanvasImages* images = canvas->getImages(kind);
        if (images && m_textLineSnippets->offer(images->getImage()))
        {
            break;
        }
    }
}

void PDFAppOcrCanvasWords::onTextLineSnippetReady()
{
    PDFAppOcrTextLineDialog* dialog = qobject_cast<PDFAppOcrTextLineDialog*>(m_dialog.data());
    PDFAppOcrWordSnippetView* view = dialog ? dialog->getSnippetView() : nullptr;
    if (view && m_textLineSnippets && !PDFDeferredDeletion::isRetired(this))
    {
        view->setSnippet(m_textLineSnippets->getSnippet());
    }
}

PDFAppOcrCanvasWords::~PDFAppOcrCanvasWords()
{
    // The modes and the providers leave the arbiter in their destructors (the rule of the two sides)
    m_textLineMode.reset();
    m_editBoxMode.reset();
    m_handleProvider.reset();
    m_wordProvider.reset();
}

void PDFAppOcrCanvasWords::registerPart()
{
    // Stage O3, package WORDS: a words part for each canvas, the items of More and of the page menu
    PDFAppOcrContributions::addTool(std::make_shared<PDFAppOcrWordsContribution>());
    PDFAppOcrContributions::addMoreItem(PDFAppOcrMoreGroup::Word, std::make_shared<PDFAppOcrWordsMenuItem>(Command::EditBox, 10));
    PDFAppOcrContributions::addMoreItem(PDFAppOcrMoreGroup::Word, std::make_shared<PDFAppOcrWordsMenuItem>(Command::InsertWord, 50));
    PDFAppOcrContributions::addMoreItem(PDFAppOcrMoreGroup::Line, std::make_shared<PDFAppOcrWordsMenuItem>(Command::AddTextLine, 10));
    PDFAppOcrContributions::addMenu(PDFAppOcrMenuPoint::PageRow, std::make_shared<PDFAppOcrWordsMenuItem>(Command::AddTextLine, 210));
}

PDFAppOcrCanvasWords* PDFAppOcrCanvasWords::get(PDFAppOcrWorkspace* workspace)
{
    // The word provider of the arbiter is the one of the words part of the canvas
    const PDFAppOcrCanvasArbiter* arbiter = workspace && !workspace->isShutDown() ? workspace->getArbiter() : nullptr;
    const PDFAppOcrWordHitProvider* provider = arbiter ? dynamic_cast<const PDFAppOcrWordHitProvider*>(arbiter->getHitProvider(PDFAppOcrHitKind::Word)) : nullptr;
    PDFAppOcrCanvasWords* words = provider ? provider->getWords() : nullptr;
    return words && !PDFDeferredDeletion::isRetired(words) ? words : nullptr;
}

PDFAppOcrCanvasPart* PDFAppOcrCanvasWords::getCanvas() const
{
    return m_canvas.data();
}

PDFAppOcrWorkspace* PDFAppOcrCanvasWords::getWorkspace() const
{
    PDFAppOcrWorkspace* workspace = m_workspace.data();
    return workspace && !workspace->isShutDown() ? workspace : nullptr;
}

PDFAppOcrCanvasArbiter* PDFAppOcrCanvasWords::getArbiter() const
{
    return getWorkspace() ? m_arbiter.data() : nullptr;
}

PDFOCRDocumentState* PDFAppOcrCanvasWords::getState() const
{
    return getWorkspace() ? m_state.data() : nullptr;
}

PDFOCRReviewCursor* PDFAppOcrCanvasWords::getCursor() const
{
    return getWorkspace() ? m_cursor.data() : nullptr;
}

qreal PDFAppOcrCanvasWords::getDistance(const PDFOCRQuad& quad, const QPointF& point)
{
    // Inside of the quad (also a rotated one): 0; else the distance from its nearest edge
    const QPolygonF polygon = quad.toPolygon();
    if (polygon.size() != 4)
    {
        return std::numeric_limits<qreal>::infinity();
    }
    if (polygon.containsPoint(point, Qt::OddEvenFill))
    {
        return 0.0;
    }

    qreal distance = std::numeric_limits<qreal>::infinity();
    for (int i = 0; i < 4; ++i)
    {
        distance = qMin(distance, PDFAppOcrWordsHelper::getSegmentDistance(polygon[i], polygon[(i + 1) % 4], point));
    }
    return distance;
}

PDFAppOcrCanvasHit PDFAppOcrCanvasWords::hitWord(PDFInteger pageIndex, const QPointF& pagePoint, qreal tolerance) const
{
    PDFAppOcrCanvasHit hit;
    hit.pageIndex = pageIndex;

    // Rule B: the words of the review answer only while the review is built
    const PDFAppOcrCanvasPart* canvas = m_canvas.data();
    if (!canvas || !getWorkspace() || PDFDeferredDeletion::isRetired(this) || !PDFAppOcrFeatures::isBuilt(PDFAppOcrFeature::ReviewTab))
    {
        return hit;
    }

    const PDFOCRPageResult* result = canvas->getShownResult();
    if (!result || result->pageIndex != pageIndex || pageIndex < 0)
    {
        return hit;
    }

    // One pass over the words of the page (bounded by the hard limit of the data model); the first word
    // containing the point wins, else the nearest one within the tolerance
    const qreal limit = qMax<qreal>(0.0, tolerance);
    qreal bestDistance = std::numeric_limits<qreal>::infinity();
    int bestId = 0;
    int examined = 0;
    bool isInside = false;
    for (const PDFOCRBlock& block : result->blocks)
    {
        for (const PDFOCRLine& line : block.lines)
        {
            for (const PDFOCRWord& word : line.words)
            {
                if (isInside || ++examined > PDFOCRValidator::MaximumWordsPerPage)
                {
                    break;
                }
                if (!word.quad.isValid() || !word.quad.boundingRect().adjusted(-limit, -limit, limit, limit).contains(pagePoint))
                {
                    continue;
                }

                const qreal distance = getDistance(word.quad, pagePoint);
                if (distance <= limit && distance < bestDistance)
                {
                    bestDistance = distance;
                    bestId = word.id;
                    isInside = distance <= 0.0;
                }
            }
        }
    }

    if (bestId > 0)
    {
        hit.kind = PDFAppOcrHitKind::Word;
        hit.id = bestId;
    }
    return hit;
}

PDFAppOcrCanvasHit PDFAppOcrCanvasWords::hitHandle(PDFInteger pageIndex, const QPointF& pagePoint, qreal tolerance) const
{
    PDFAppOcrCanvasHit hit;
    hit.pageIndex = pageIndex;

    // The handles are those of Edit box, while it is active on this page
    const PDFAppOcrCanvasArbiter* arbiter = getArbiter();
    const PDFAppOcrEditBoxMode* mode = m_editBoxMode.get();
    if (!arbiter || !mode || arbiter->getActiveMode() != mode || mode->getPageIndex() != pageIndex || PDFDeferredDeletion::isRetired(this))
    {
        return hit;
    }

    // A handle is HANDLE_SIZE pixels large; the tolerance is HIT_TOLERANCE pixels as a length of the page
    const qreal pixel = tolerance > 0.0 ? tolerance / PDFAppOcrCanvasPart::HIT_TOLERANCE : 0.0;
    const qreal radius = tolerance + pixel * HANDLE_SIZE * 0.5;
    const PDFOCRQuad& quad = mode->getQuad();
    qreal bestDistance = std::numeric_limits<qreal>::infinity();
    for (int corner = 0; corner < 4; ++corner)
    {
        const qreal distance = QLineF(quad.points[corner], pagePoint).length();
        if (distance <= radius && distance < bestDistance)
        {
            bestDistance = distance;
            hit.kind = PDFAppOcrHitKind::Handle;
            hit.id = corner;
            hit.ownerId = mode->getWordId();
        }
    }
    return hit;
}

bool PDFAppOcrCanvasWords::isPopupOpen() const
{
    const PDFAppOcrWordPopup* popup = m_popup.data();
    return popup && !PDFDeferredDeletion::isRetired(popup) && popup->isVisible();
}

bool PDFAppOcrCanvasWords::openPopup()
{
    PDFAppOcrCanvasPart* canvas = m_canvas.data();
    PDFAppOcrCanvasView* view = canvas ? canvas->getCanvasView() : nullptr;
    if (!view || !getCursor() || PDFDeferredDeletion::isRetired(this))
    {
        return false;
    }

    // One popup, a child of the view (it scrolls with the page)
    PDFAppOcrWordPopup* popup = m_popup.data();
    if (!popup || PDFDeferredDeletion::isRetired(popup))
    {
        popup = new PDFAppOcrWordPopup(this, view);
        m_popup = popup;
    }

    if (!popup->showWord())
    {
        closePopup();
        return false;
    }
    notifyPopupChanged();
    return true;
}

void PDFAppOcrCanvasWords::closePopup()
{
    // A close from a slot of the popup's own subtree (its button, its key): retireLater - hidden now,
    // retired from the event loop; the focus goes back to the canvas
    PDFAppOcrWordPopup* popup = m_popup.data();
    m_popup = nullptr;
    if (!popup || PDFDeferredDeletion::isRetired(popup))
    {
        return;
    }

    const bool hadFocus = popup->isAncestorOf(QApplication::focusWidget());
    const QString droppedText = m_isConsumingText ? QString() : popup->getDroppedText();
    PDFDeferredDeletion::retireLater(popup);
    if (!droppedText.isEmpty())
    {
        noteDroppedText(droppedText);
    }
    PDFAppOcrCanvasPart* canvas = m_canvas.data();
    if (hadFocus && canvas && canvas->getCanvasView() && !PDFDeferredDeletion::isRetired(canvas))
    {
        canvas->getCanvasView()->setFocus(Qt::OtherFocusReason);
    }
    notifyPopupChanged();
}

void PDFAppOcrCanvasWords::notifyPopupChanged()
{
    // From the event loop: the caller may be a slot of the popup itself, and the status of the tool is foreign code
    if (m_isPopupChangeQueued || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }
    m_isPopupChangeQueued = true;
    QMetaObject::invokeMethod(this, &PDFAppOcrCanvasWords::onPopupChangeQueued, Qt::QueuedConnection);
}

void PDFAppOcrCanvasWords::onPopupChangeQueued()
{
    m_isPopupChangeQueued = false;
    const bool isOpen = isPopupOpen();
    if (PDFDeferredDeletion::isRetired(this) || isOpen == m_wasPopupOpen)
    {
        return;
    }

    // The last call
    m_wasPopupOpen = isOpen;
    Q_EMIT popupChanged();
}

PDFOCRReviewCommandResult PDFAppOcrCanvasWords::executeCommand(PDFOCRReviewCommand command, const QString& typedText)
{
    PDFOCRReviewCommandResult result;
    PDFOCRReviewCursor* cursor = getCursor();
    if (!cursor || PDFDeferredDeletion::isRetired(this))
    {
        result.outcome = PDFOCRPartOutcome::refused(PDFOCRReviewCursor::getNoWordSelectedText());
        return result;
    }

    // ONE entry of the commands of a word: the guard, the edit (one undo step), the move. The cursor
    // emits currentWordChanged inside: the popup follows the new current word in the slot (Confirm saves the
    // typed text: no notice of a dropped one)
    QPointer<PDFAppOcrCanvasWords> self(this);
    m_isConsumingText = command == PDFOCRReviewCommand::ConfirmAndNext;
    result = cursor->execute(command, typedText);
    if (!self)
    {
        return result;
    }
    m_isConsumingText = false;

    if (!result.outcome.isDone())
    {
        if (PDFAppOcrWordPopup* popup = m_popup.data())
        {
            popup->showRefusal(result.outcome.reason);
        }
        return result;
    }

    // The review is complete after Confirm (frame convert-ocr-review-complete): the popup closes
    if (command == PDFOCRReviewCommand::ConfirmAndNext && result.isReviewComplete && !result.isMoved)
    {
        closePopup();
    }
    else if (PDFAppOcrWordPopup* popup = m_popup.data())
    {
        popup->refresh();
    }
    return result;
}

void PDFAppOcrCanvasWords::noteDroppedText(const QString& notice)
{
    if (notice.isEmpty() || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // From the event loop: the caller is inside of a slot of the cursor or of the popup; the host is foreign code
    m_pendingNotice = notice;
    if (!m_isNoticeQueued)
    {
        m_isNoticeQueued = true;
        QMetaObject::invokeMethod(this, &PDFAppOcrCanvasWords::onNoticeQueued, Qt::QueuedConnection);
    }
}

void PDFAppOcrCanvasWords::onNoticeQueued()
{
    m_isNoticeQueued = false;
    const QString notice = std::move(m_pendingNotice);
    m_pendingNotice.clear();
    if (notice.isEmpty() || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // The last call: a transient message of the host of the tool, as the panel tells it
    m_lastNotice = notice;
    if (PDFAppToolHost* host = PDFAppOcrPageCommands::getHost(getWorkspace()))
    {
        host->showTransientMessage(notice);
    }
}

void PDFAppOcrCanvasWords::requestPanel()
{
    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // The cursor holds the word already: the popup closes, the tab Review is asked for (the last call)
    closePopup();
    Q_EMIT panelRequested();
}

PDFOCRPartOutcome PDFAppOcrCanvasWords::getCommandGuard(Command command, const PDFAppOcrMenuTarget& target) const
{
    PDFOCRDocumentState* state = getState();
    if (!state || target.pageIndex < 0)
    {
        return PDFOCRPartOutcome::refused(PDFOCRReviewEdits::getRefusalText(PDFOCRPageEditRefusal::NoPage, target.pageIndex));
    }

    const PDFOCRReviewEdits edits(state);
    switch (command)
    {
        case Command::EditBox:
        case Command::InsertWord:
        {
            const PDFOCRPartOutcome guard = edits.getPageEditGuard(target.pageIndex);
            if (!guard.isDone())
            {
                return guard;
            }

            const PDFOCRPageResult* result = state->getSession()->getPage(target.pageIndex);
            const PDFOCRWord* word = result ? result->findWord(target.wordId) : nullptr;
            const bool isWord = word && (command == Command::InsertWord || word->quad.isValid());
            return isWord ? PDFOCRPartOutcome::done() : PDFOCRPartOutcome::refused(PDFAppOcrWordTexts::getWordGoneText());
        }

        case Command::AddTextLine:
            return edits.getTextLineGuard(target.pageIndex);

        case Command::None:
            break;
    }
    return PDFOCRPartOutcome::refused(QString());
}

void PDFAppOcrCanvasWords::showRefusal(const QString& reason)
{
    m_lastRefusal = reason;
    if (reason.isEmpty())
    {
        return;
    }

    // As the commands of the page tell it: a transient message of the host of the tool (the last call)
    if (PDFAppToolHost* host = PDFAppOcrPageCommands::getHost(getWorkspace()))
    {
        host->showTransientMessage(reason);
    }
}

bool PDFAppOcrCanvasWords::showPage(PDFInteger pageIndex)
{
    PDFAppOcrWorkspace* workspace = getWorkspace();
    if (!workspace)
    {
        return false;
    }
    if (workspace->getCurrentPage() != pageIndex)
    {
        workspace->setCurrentPage(pageIndex);
    }
    const PDFAppOcrCanvasPart* canvas = m_canvas.data();
    return canvas && canvas->getShownPage() == pageIndex;
}

void PDFAppOcrCanvasWords::requestPageFingerprint(PDFInteger pageIndex)
{
    Q_UNUSED(pageIndex);

    // The page pass delivers the fingerprints of all pages, the visible ones first: a pass, which does not
    // run, is started; nothing waits for it
    PDFAppOcrWorkspace* workspace = getWorkspace();
    PDFOCRPagePass* pagePass = workspace ? workspace->getPagePass() : nullptr;
    if (pagePass && !pagePass->isRunning())
    {
        pagePass->start();
    }
}

PDFOCRPartOutcome PDFAppOcrCanvasWords::startEditBox(PDFInteger pageIndex, int wordId)
{
    PDFAppOcrCanvasArbiter* arbiter = getArbiter();
    PDFOCRReviewCursor* cursor = getCursor();
    if (!arbiter || !cursor || PDFDeferredDeletion::isRetired(this))
    {
        return PDFOCRPartOutcome::refused(PDFAppOcrWordTexts::getWordGoneText());
    }

    // The guard of the page first: a refusal is shown, the mode does not start
    const PDFOCRPartOutcome guard = getCommandGuard(Command::EditBox, PDFAppOcrMenuTarget{ pageIndex, wordId, 0, 0 });
    if (!guard.isDone())
    {
        showRefusal(guard.reason);
        return guard;
    }

    // The word becomes the current word (the workspace shows its page); the popup gives way to the box
    QPointer<PDFAppOcrCanvasWords> self(this);
    cursor->setCurrentWord(pageIndex, wordId);
    if (!self || PDFDeferredDeletion::isRetired(this) || !showPage(pageIndex))
    {
        return PDFOCRPartOutcome::refused(PDFAppOcrWordTexts::getWordGoneText());
    }
    closePopup();

    m_editBoxMode->setWord(pageIndex, wordId);
    arbiter->setActiveMode(m_editBoxMode.get());
    if (!self || arbiter->getActiveMode() != m_editBoxMode.get())
    {
        return PDFOCRPartOutcome::refused(PDFAppOcrWordTexts::getWordGoneText());
    }
    return PDFOCRPartOutcome::done();
}

PDFOCRPartOutcome PDFAppOcrCanvasWords::startInsertWord(PDFInteger pageIndex, int wordId)
{
    PDFOCRDocumentState* state = getState();
    PDFAppOcrCanvasPart* canvas = m_canvas.data();
    if (!state || !canvas || PDFDeferredDeletion::isRetired(this))
    {
        return PDFOCRPartOutcome::refused(PDFAppOcrWordTexts::getWordGoneText());
    }

    const PDFOCRPartOutcome guard = getCommandGuard(Command::InsertWord, PDFAppOcrMenuTarget{ pageIndex, wordId, 0, 0 });
    if (!guard.isDone())
    {
        showRefusal(guard.reason);
        return guard;
    }

    // The line and the block of the word, numbered from 1 (bounded by the blocks and lines of the page)
    const PDFOCRPageResult* result = state->getSession()->getPage(pageIndex);
    const PDFOCRWord* word = result ? result->findWord(wordId) : nullptr;
    int lineNumber = 0;
    int blockNumber = 0;
    int lineId = 0;
    for (size_t block = 0; result && block < result->blocks.size() && lineId == 0; ++block)
    {
        const std::vector<PDFOCRLine>& lines = result->blocks[block].lines;
        for (size_t line = 0; line < lines.size() && lineId == 0; ++line)
        {
            for (const PDFOCRWord& lineWord : lines[line].words)
            {
                if (lineWord.id == wordId)
                {
                    lineNumber = int(line) + 1;
                    blockNumber = int(block) + 1;
                    lineId = lines[line].id;
                    break;
                }
            }
        }
    }
    if (!word || lineId == 0)
    {
        const PDFOCRPartOutcome refusal = PDFOCRPartOutcome::refused(PDFAppOcrWordTexts::getWordGoneText());
        showRefusal(refusal.reason);
        return refusal;
    }

    // One dialog at a time; parented to the window, it belongs to this part (its end closes it unanswered)
    if (QDialog* oldDialog = m_dialog.data())
    {
        // Its late Rejected answers nobody (C-5)
        m_dialog = nullptr;
        m_answer = nullptr;
        PDFDeferredDeletion::retire(oldDialog);
    }
    PDFAppOcrInsertWordDialog* dialog = new PDFAppOcrInsertWordDialog(word->text, lineNumber, blockNumber, canvas->window());
    PDFDeferredDeletion::setOwner(dialog, this);
    m_dialog = dialog;
    m_dialogPage = pageIndex;
    m_dialogLineId = lineId;
    m_dialogWordId = wordId;
    if (PDFAppDialogAnswer* answer = PDFAppDialogAnswer::show(dialog, this, &PDFAppOcrCanvasWords::onInsertWordAnswered))
    {
        answer->setDeleteDialog(true);
        m_answer = answer;
    }
    return PDFOCRPartOutcome::done();
}

PDFOCRPartOutcome PDFAppOcrCanvasWords::startTextLine(PDFInteger pageIndex)
{
    PDFAppOcrCanvasArbiter* arbiter = getArbiter();
    PDFOCRDocumentState* state = getState();
    if (!arbiter || !state || PDFDeferredDeletion::isRetired(this))
    {
        return PDFOCRPartOutcome::refused(PDFOCRReviewEdits::getRefusalText(PDFOCRPageEditRefusal::NoRevision, pageIndex));
    }

    // The guard of a text line BEFORE the rectangle is drawn; a page whose fingerprint is not known
    // yet is asked from the page pass (nothing waits) and refused with the reason
    const PDFOCRReviewEdits edits(state);
    const PDFOCRPartOutcome guard = edits.getTextLineGuard(pageIndex);
    if (!guard.isDone())
    {
        if (edits.getTextLineRefusal(pageIndex) == PDFOCRPageEditRefusal::FingerprintUnknown)
        {
            requestPageFingerprint(pageIndex);
        }
        showRefusal(guard.reason);
        return guard;
    }

    QPointer<PDFAppOcrCanvasWords> self(this);
    if (!showPage(pageIndex) || !self)
    {
        return PDFOCRPartOutcome::refused(PDFOCRReviewEdits::getRefusalText(PDFOCRPageEditRefusal::NoPage, pageIndex));
    }
    closePopup();

    m_textLineMode->setPage(pageIndex);
    arbiter->setActiveMode(m_textLineMode.get());
    if (!self || arbiter->getActiveMode() != m_textLineMode.get())
    {
        return PDFOCRPartOutcome::refused(PDFOCRReviewEdits::getRefusalText(PDFOCRPageEditRefusal::NoPage, pageIndex));
    }
    return PDFOCRPartOutcome::done();
}

void PDFAppOcrCanvasWords::requestTextLine(PDFInteger pageIndex, const PDFOCRQuad& quad)
{
    PDFAppOcrCanvasPart* canvas = m_canvas.data();
    if (!canvas || PDFDeferredDeletion::isRetired(this) || !quad.isValid())
    {
        return;
    }

    // The text of the line (frame convert-ocr-text-line); the rectangle stays drawn under the dialog
    if (QDialog* oldDialog = m_dialog.data())
    {
        // Its late Rejected answers nobody (C-5)
        m_dialog = nullptr;
        m_answer = nullptr;
        PDFDeferredDeletion::retire(oldDialog);
    }
    PDFAppOcrTextLineDialog* dialog = new PDFAppOcrTextLineDialog(pageIndex, canvas->window());
    PDFDeferredDeletion::setOwner(dialog, this);
    m_dialog = dialog;
    m_dialogPage = pageIndex;
    m_dialogQuad = quad;

    // Frame 73: the image of the drawn area, cut from the image of the canvas the user drew on (B7); the
    // placeholder until an image of the page and of the revision is there
    if (m_textLineSnippets && dialog->getSnippetView())
    {
        PDFOCRCanvasSnippetRequest request;
        request.key = quint64(++m_textLineSnippetKey);
        request.pageIndex = pageIndex;
        request.revision = getState() ? getState()->getRevision() : 0;
        request.pageRect = PDFAppOcrWordSnippetView::getRectangleArea(quad.boundingRect());
        request.markRect = quad.boundingRect();
        request.maximumSize = dialog->getSnippetView()->getRequestSize();
        m_textLineSnippets->cancel();
        if (m_textLineSnippets->request(request).isDone())
        {
            onCanvasImageReady();
        }
    }

    if (PDFAppDialogAnswer* answer = PDFAppDialogAnswer::show(dialog, this, &PDFAppOcrCanvasWords::onTextLineAnswered))
    {
        answer->setDeleteDialog(true);
        m_answer = answer;
    }
}

void PDFAppOcrCanvasWords::endMode()
{
    PDFAppOcrCanvasArbiter* arbiter = getArbiter();
    const PDFAppOcrCanvasMode* mode = arbiter ? arbiter->getActiveMode() : nullptr;
    if (mode && (mode == m_editBoxMode.get() || mode == m_textLineMode.get()))
    {
        // The last call: the arbiter tells the GUI (the status) that the mode ended
        arbiter->setActiveMode(nullptr);
    }
}

void PDFAppOcrCanvasWords::onPointerPressed(const PDFAppOcrCanvasHit& hit)
{
    // A press elsewhere than on a word closes the popup (a press on a word moves it at the release)
    if (hit.kind != PDFAppOcrHitKind::Word && isPopupOpen())
    {
        closePopup();
    }
}

bool PDFAppOcrCanvasWords::pressWord(const PDFAppOcrCanvasHit& hit, const PDFAppOcrCanvasPointer& pointer)
{
    if (hit.kind != PDFAppOcrHitKind::Word || !getCursor() || PDFDeferredDeletion::isRetired(this))
    {
        return false;
    }

    // The click is decided at the release (a drag that starts on a word is no click)
    m_pressHit = hit;
    m_pressViewPoint = pointer.viewPoint;
    m_isPressMoved = false;
    return true;
}

void PDFAppOcrCanvasWords::moveWord(const PDFAppOcrCanvasPointer& pointer)
{
    if ((pointer.viewPoint - m_pressViewPoint).manhattanLength() >= QApplication::startDragDistance())
    {
        m_isPressMoved = true;
    }
}

void PDFAppOcrCanvasWords::releaseWord(const PDFAppOcrCanvasPointer& pointer)
{
    const PDFAppOcrCanvasHit hit = m_pressHit;
    const bool isClick = !m_isPressMoved && (pointer.viewPoint - m_pressViewPoint).manhattanLength() < QApplication::startDragDistance();
    m_pressHit = PDFAppOcrCanvasHit();
    m_isPressMoved = false;

    PDFOCRReviewCursor* cursor = getCursor();
    if (!isClick || hit.kind != PDFAppOcrHitKind::Word || !cursor || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // A click on any word: it becomes the current word, the popup opens at it (owner 2026-11-29)
    QPointer<PDFAppOcrCanvasWords> self(this);
    if (!cursor->setCurrentWord(hit.pageIndex, hit.id) || !self)
    {
        return;
    }
    openPopup();
}

void PDFAppOcrCanvasWords::cancelWordPress()
{
    m_pressHit = PDFAppOcrCanvasHit();
    m_isPressMoved = false;
}

bool PDFAppOcrCanvasWords::isKeyWanted(const QKeyEvent* event) const
{
    using H = PDFAppOcrWordsHelper;

    // Esc of an open popup; Enter or F2 open the popup at the current word of the shown page
    if (H::isKey(event, Qt::Key_Escape, Qt::NoModifier))
    {
        return isPopupOpen();
    }
    if (H::isEnter(event, Qt::NoModifier) || H::isKey(event, Qt::Key_F2, Qt::NoModifier))
    {
        const PDFAppOcrCanvasPart* canvas = m_canvas.data();
        return canvas && !canvas->getCurrentWordRect().isEmpty() && PDFAppOcrFeatures::isBuilt(PDFAppOcrFeature::ReviewTab);
    }
    return false;
}

bool PDFAppOcrCanvasWords::handleKey(QKeyEvent* event)
{
    if (!event || PDFDeferredDeletion::isRetired(this) || !isKeyWanted(event))
    {
        return false;
    }

    // The last calls; Esc drops a typed text of the popup on purpose (no notice)
    if (PDFAppOcrWordsHelper::isKey(event, Qt::Key_Escape, Qt::NoModifier))
    {
        if (PDFAppOcrWordPopup* popup = m_popup.data())
        {
            popup->dropTypedText();
        }
        closePopup();
        return true;
    }
    return openPopup();
}

int PDFAppOcrCanvasWords::populateMenu(QMenu* menu, Command command, const PDFAppOcrMenuTarget& target)
{
    // Rule B: the items of the review only while it is built
    if (!menu || !getState() || PDFDeferredDeletion::isRetired(this) || !PDFAppOcrFeatures::isBuilt(PDFAppOcrFeature::ReviewTab) || target.pageIndex < 0)
    {
        return 0;
    }

    QString text;
    QString iconName;
    QString objectName;
    switch (command)
    {
        case Command::EditBox:
            text = PDFAppOcrWordTexts::getEditBoxText();
            iconName = QStringLiteral("box-edit");
            objectName = QStringLiteral("ocrWordEditBox");
            break;

        case Command::InsertWord:
            text = PDFAppOcrWordTexts::getInsertWordText();
            iconName = QStringLiteral("plus");
            objectName = QStringLiteral("ocrWordInsertAfter");
            break;

        case Command::AddTextLine:
            text = PDFAppOcrWordTexts::getAddTextLineText();
            iconName = QStringLiteral("text-line-add");
            objectName = QStringLiteral("ocrLineAddTextLine");
            break;

        case Command::None:
            return 0;
    }

    // The items of a word need the word
    if ((command == Command::EditBox || command == Command::InsertWord) && target.wordId <= 0)
    {
        return 0;
    }

    QAction* action = new QAction(PDFThemeIcons::getIcon(iconName), text, menu);
    action->setObjectName(objectName);
    action->setProperty(PDFAppOcrWordsHelper::COMMAND_PROPERTY, int(command));
    action->setProperty(PDFAppOcrWordsHelper::PAGE_PROPERTY, qlonglong(target.pageIndex));
    action->setProperty(PDFAppOcrWordsHelper::WORD_PROPERTY, target.wordId);

    // Disabled with the reason of its guard; a text line on a page, whose fingerprint is not known yet,
    // stays enabled (its start asks the page pass and tells the refusal)
    const PDFOCRPartOutcome guard = getCommandGuard(command, target);
    const bool isFingerprintUnknown = command == Command::AddTextLine && PDFOCRReviewEdits(getState()).getTextLineRefusal(target.pageIndex) == PDFOCRPageEditRefusal::FingerprintUnknown;
    const bool isEnabled = guard.isDone() || isFingerprintUnknown;
    action->setEnabled(isEnabled);
    if (!isEnabled)
    {
        QString name = text;
        if (name.endsWith(QChar(0x2026)))
        {
            name.chop(1);
        }
        action->setToolTip(PDFAppOcrWordTexts::getUnavailableText(name, guard.reason));
        menu->setToolTipsVisible(true);
    }
    menu->addAction(action);

    // The menu belongs to the workspace: its action is a foreign sender; its slot queues the start
    PDFDeferredDeletion::connect(action, &QAction::triggered, this, &PDFAppOcrCanvasWords::onMenuActionTriggered);
    return 1;
}

void PDFAppOcrCanvasWords::retire()
{
    // Nothing of this part is asked any more: the providers leave the arbiter, a mode of this part
    // ends (its drag is dropped, nothing is written); nothing of this part is emitted
    PDFAppOcrCanvasArbiter* arbiter = m_arbiter.data();
    if (!arbiter)
    {
        return;
    }

    arbiter->removeHitProvider(m_wordProvider.get());
    arbiter->removeHitProvider(m_handleProvider.get());
    for (PDFAppOcrCanvasMode* mode : { static_cast<PDFAppOcrCanvasMode*>(m_editBoxMode.get()), static_cast<PDFAppOcrCanvasMode*>(m_textLineMode.get()) })
    {
        if (mode && arbiter->getActiveMode() == mode)
        {
            arbiter->removeMode(mode);
            mode->deactivate();
        }
    }
}

void PDFAppOcrCanvasWords::onCurrentWordChanged()
{
    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // Edit box belongs to its word: another current word ends it
    const PDFOCRReviewCursor* cursor = getCursor();
    const PDFOCRReviewWord current = cursor ? cursor->getCurrentWord() : PDFOCRReviewWord();
    const PDFAppOcrCanvasArbiter* arbiter = getArbiter();
    if (arbiter && arbiter->getActiveMode() == m_editBoxMode.get() &&
        !(current == PDFOCRReviewWord{ m_editBoxMode->getPageIndex(), m_editBoxMode->getWordId() }))
    {
        QPointer<PDFAppOcrCanvasWords> self(this);
        endMode();
        if (!self)
        {
            return;
        }
    }

    // The popup follows the cursor (also to another page, which the workspace shows) or closes
    if (PDFAppOcrWordPopup* popup = m_popup.data(); popup && !PDFDeferredDeletion::isRetired(popup))
    {
        if (!popup->showWord())
        {
            closePopup();
        }
    }
}

void PDFAppOcrCanvasWords::onReviewChanged()
{
    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // The states and the guards of the popup (a command of the panel, Undo); a word gone closes it
    if (PDFAppOcrWordPopup* popup = m_popup.data(); popup && !PDFDeferredDeletion::isRetired(popup))
    {
        if (!popup->showWord())
        {
            closePopup();
        }
    }

    // Edit box of a word, which is gone (Undo of its insertion, a merge)
    const PDFAppOcrCanvasArbiter* arbiter = getArbiter();
    const PDFAppOcrCanvasPart* canvas = m_canvas.data();
    const PDFOCRPageResult* result = canvas ? canvas->getShownResult() : nullptr;
    if (arbiter && arbiter->getActiveMode() == m_editBoxMode.get() && (!result || !result->findWord(m_editBoxMode->getWordId())))
    {
        endMode();
    }
}

void PDFAppOcrCanvasWords::onCurrentPageChanged()
{
    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // A mode belongs to its page: another page ends it (a drag in progress writes nothing)
    const PDFAppOcrCanvasArbiter* arbiter = getArbiter();
    const PDFAppOcrCanvasMode* mode = arbiter ? arbiter->getActiveMode() : nullptr;
    const PDFAppOcrCanvasPart* canvas = m_canvas.data();
    const PDFInteger shownPage = canvas ? canvas->getShownPage() : -1;
    const bool isModeOfOtherPage = (mode == m_editBoxMode.get() && m_editBoxMode->getPageIndex() != shownPage) ||
                                   (mode == m_textLineMode.get() && m_textLineMode->getPageIndex() != shownPage);
    QPointer<PDFAppOcrCanvasWords> self(this);
    if (isModeOfOtherPage)
    {
        endMode();
        if (!self)
        {
            return;
        }
    }

    // The popup stays only for the current word on the shown page (the cursor moved to another page)
    const PDFOCRReviewCursor* cursor = getCursor();
    if (isPopupOpen() && (!cursor || cursor->getCurrentWord().pageIndex != shownPage))
    {
        closePopup();
    }
}

void PDFAppOcrCanvasWords::onRevisionChanged()
{
    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // A new revision: the mode ends (a drag writes nothing), the popup closes, an open dialog stays
    // (its answer asks the guard of the new revision)
    QPointer<PDFAppOcrCanvasWords> self(this);
    endMode();
    if (self)
    {
        closePopup();
    }
}

void PDFAppOcrCanvasWords::onCanvasZoomChanged()
{
    // The popup stays at its word (the view has another size)
    if (PDFAppOcrWordPopup* popup = m_popup.data(); popup && !PDFDeferredDeletion::isRetired(this) && !PDFDeferredDeletion::isRetired(popup))
    {
        popup->refresh();
    }
}

void PDFAppOcrCanvasWords::onMenuActionTriggered()
{
    // A slot of a menu queues its work (the menu is read by Qt after the emission)
    const QAction* action = qobject_cast<const QAction*>(sender());
    if (!action || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    m_pendingCommand = Command(action->property(PDFAppOcrWordsHelper::COMMAND_PROPERTY).toInt());
    m_pendingTarget = PDFAppOcrMenuTarget();
    m_pendingTarget.pageIndex = PDFInteger(action->property(PDFAppOcrWordsHelper::PAGE_PROPERTY).toLongLong());
    m_pendingTarget.wordId = action->property(PDFAppOcrWordsHelper::WORD_PROPERTY).toInt();
    if (!m_isCommandQueued)
    {
        m_isCommandQueued = true;
        QMetaObject::invokeMethod(this, &PDFAppOcrCanvasWords::onCommandQueued, Qt::QueuedConnection);
    }
}

void PDFAppOcrCanvasWords::onCommandQueued()
{
    m_isCommandQueued = false;
    const Command command = m_pendingCommand;
    const PDFAppOcrMenuTarget target = m_pendingTarget;
    m_pendingCommand = Command::None;
    m_pendingTarget = PDFAppOcrMenuTarget();
    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // The last calls
    switch (command)
    {
        case Command::EditBox:
            startEditBox(target.pageIndex, target.wordId);
            break;

        case Command::InsertWord:
            startInsertWord(target.pageIndex, target.wordId);
            break;

        case Command::AddTextLine:
            startTextLine(target.pageIndex);
            break;

        case Command::None:
            break;
    }
}

void PDFAppOcrCanvasWords::onInsertWordAnswered(int code)
{
    // Only the answer of the open dialog counts: a replaced one answers Rejected later, from the event loop (C-5)
    if (!sender() || sender() != m_answer.data())
    {
        return;
    }
    m_answer = nullptr;

    const PDFAppOcrInsertWordDialog* dialog = qobject_cast<const PDFAppOcrInsertWordDialog*>(m_dialog.data());
    const QString text = dialog ? dialog->getText() : QString();
    const PDFInteger pageIndex = m_dialogPage;
    const int lineId = m_dialogLineId;
    const int afterWordId = m_dialogWordId;
    m_dialog = nullptr;
    m_dialogPage = -1;

    PDFOCRDocumentState* state = getState();
    if (code != QDialog::Accepted || text.isEmpty() || !state || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // The guard again (the page may have changed while the dialog was open), then ONE edit of the session
    const PDFOCRPartOutcome guard = PDFOCRReviewEdits(state).getPageEditGuard(pageIndex);
    if (!guard.isDone())
    {
        showRefusal(guard.reason);
        return;
    }

    int newWordId = 0;
    QPointer<PDFAppOcrCanvasWords> self(this);
    if (!state->getSession()->insertWord(pageIndex, lineId, afterWordId, text, PDFOCRQuad(), &newWordId) || newWordId <= 0)
    {
        if (self)
        {
            showRefusal(PDFAppOcrWordTexts::getWordGoneText());
        }
        return;
    }

    // The new word becomes the current word (its box is estimated: Edit box adjusts it); the last call
    if (self)
    {
        if (PDFOCRReviewCursor* cursor = getCursor())
        {
            cursor->setCurrentWord(pageIndex, newWordId);
        }
    }
}

void PDFAppOcrCanvasWords::onTextLineAnswered(int code)
{
    // Only the answer of the open dialog counts: a replaced one answers Rejected later, from the event loop (C-5)
    if (!sender() || sender() != m_answer.data())
    {
        return;
    }
    m_answer = nullptr;

    const PDFAppOcrTextLineDialog* dialog = qobject_cast<const PDFAppOcrTextLineDialog*>(m_dialog.data());
    const QString text = dialog ? dialog->getText() : QString();
    const PDFInteger pageIndex = m_dialogPage;
    const PDFOCRQuad quad = m_dialogQuad;
    m_dialog = nullptr;
    m_dialogPage = -1;
    m_dialogQuad = PDFOCRQuad();
    if (m_textLineSnippets)
    {
        m_textLineSnippets->cancel();
    }
    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // The drawing ends with the answer, accepted or not
    if (m_textLineMode)
    {
        m_textLineMode->setPendingQuad(std::nullopt);
    }
    QPointer<PDFAppOcrCanvasWords> self(this);
    endMode();
    PDFOCRDocumentState* state = self ? getState() : nullptr;
    if (code != QDialog::Accepted || text.isEmpty() || !state)
    {
        return;
    }

    // The special edit of the line (a page without a result too): ONE undo step
    PDFOCRReviewEdits edits(state);
    int newLineId = 0;
    const PDFOCRPartOutcome outcome = edits.addTextLine(pageIndex, text, quad, &newLineId);
    if (!self)
    {
        return;
    }
    if (!outcome.isDone())
    {
        if (edits.getTextLineRefusal(pageIndex) == PDFOCRPageEditRefusal::FingerprintUnknown)
        {
            requestPageFingerprint(pageIndex);
        }
        showRefusal(outcome.reason);
        return;
    }

    // The first word of the new line becomes the current word (the last call)
    const PDFOCRPageResult* result = state->getSession()->getPage(pageIndex);
    const PDFOCRLine* line = result ? result->findLine(newLineId) : nullptr;
    PDFOCRReviewCursor* cursor = getCursor();
    if (line && !line->words.empty() && cursor)
    {
        cursor->setCurrentWord(pageIndex, line->words.front().id);
    }
}

// -------------------------------------------------------------------------
// PDFAppOcrWordsContribution, PDFAppOcrWordsMenuItem
// -------------------------------------------------------------------------

PDFAppOcrWordsContribution::~PDFAppOcrWordsContribution() = default;

void PDFAppOcrWordsContribution::attach(const PDFAppOcrToolParts& parts) const
{
    // A words part for the canvas of the tool (none while the canvas of the tool is not built)
    PDFAppOcrCanvasPart* canvas = qobject_cast<PDFAppOcrCanvasPart*>(parts.canvas);
    if (canvas && parts.workspace && !parts.workspace->isShutDown() && !canvas->findChild<PDFAppOcrCanvasWords*>(QString(), Qt::FindDirectChildrenOnly))
    {
        new PDFAppOcrCanvasWords(canvas, parts.workspace);
    }
}

PDFAppOcrWordsMenuItem::PDFAppOcrWordsMenuItem(PDFAppOcrCanvasWords::Command command, int order) :
    m_command(command),
    m_order(order)
{

}

PDFAppOcrWordsMenuItem::~PDFAppOcrWordsMenuItem() = default;

int PDFAppOcrWordsMenuItem::populate(QMenu* menu, PDFAppOcrWorkspace* workspace, const PDFAppOcrMenuTarget& target) const
{
    // The words part of the canvas of the workspace adds the item (none without a canvas)
    PDFAppOcrCanvasWords* words = PDFAppOcrCanvasWords::get(workspace);
    return words ? words->populateMenu(menu, m_command, target) : 0;
}

}   // namespace pdf

#include "moc_pdfappocrwords.cpp"
