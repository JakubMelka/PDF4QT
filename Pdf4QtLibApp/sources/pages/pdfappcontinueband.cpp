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

#include "pdfappcontinueband.h"

#include "pdfcomponentbadges.h"
#include "pdfdeferreddeletion.h"
#include "pdfstylepainter.h"
#include "pdfstylepainterguard.h"
#include "pdfthemefonts.h"
#include "pdfthemeiconengine.h"
#include "pdfthememanager.h"

#include <QAction>
#include <QBoxLayout>
#include <QPainter>

namespace pdf
{

/// Helpers of the band Continue
class PDFAppContinueBandHelper
{
public:
    PDFAppContinueBandHelper() = delete;

    static constexpr qreal CARD_RADIUS = 12.0;

    /// Padding of a card with its border (14 x 13 inside of the border)
    static constexpr int HORIZONTAL_PADDING = 15;
    static constexpr int VERTICAL_PADDING = 14;

    static constexpr int TEXT_SPACING = 3;
    static constexpr int BADGE_GAP = 10;
    static constexpr int BUTTON_HEIGHT = 32;
    static constexpr int CHEVRON = 16;
    static constexpr int ACTION_GAP = 8;

    /// Lines of the texts (Semi Bold 13, Regular and Semi Bold 11), as the components of the library
    static constexpr int NAME_LINE = 16;
    static constexpr int CAPTION_LINE = 13;

    static PDFAppElidedLabel* createLabel(PDFThemeFonts::Role role, PDFThemeColors::Color color, PDFComponentPainter::TextKind kind, const char* name, QWidget* parent)
    {
        PDFAppElidedLabel* label = new PDFAppElidedLabel(PDFThemeFonts::getFont(role), color, kind, parent);
        label->setObjectName(QString::fromLatin1(name));
        label->setFixedHeight(role == PDFThemeFonts::Role::BodySemiBold ? NAME_LINE : CAPTION_LINE);
        return label;
    }

    static QVBoxLayout* createColumn(QWidget* widget)
    {
        return PDFAppPageWidgets::createColumn(widget, TEXT_SPACING);
    }

    static void paintCard(QWidget* card, PDFThemeColors::Color background, PDFThemeColors::Color border)
    {
        QPainter painter(card);
        PDFStylePainterGuard guard(&painter);
        painter.setRenderHint(QPainter::Antialiasing);
        const QRectF box(card->rect());
        PDFStylePainter::fill(&painter, box, PDFStylePainter::Radii(CARD_RADIUS), background);
        PDFStylePainter::strokeInside(&painter, box, PDFStylePainter::Radii(CARD_RADIUS), border);
    }

    /// Time of the last use of a workspace: its opening or its save
    static qint64 getUseTime(const PDFWorkspace& workspace)
    {
        return qMax(workspace.opened, workspace.saved);
    }
};

/// Reading progress bar of the card (component Progress bar 78:868)
class PDFAppContinueBandBar : public QWidget
{
public:
    static constexpr int HEIGHT = 4;

    explicit PDFAppContinueBandBar(QWidget* parent) :
        QWidget(parent)
    {
        setObjectName(QStringLiteral("readingBar"));
        setFixedHeight(HEIGHT);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }

    void setProgress(qreal progress)
    {
        m_progress = progress;
        update();
    }

protected:
    virtual void paintEvent(QPaintEvent* event) override
    {
        Q_UNUSED(event);
        QPainter painter(this);
        PDFStylePainterGuard guard(&painter);
        painter.setRenderHint(QPainter::Antialiasing);
        PDFComponentPainter::State state;
        state.direction = layoutDirection();
        PDFComponentPainter::paintProgressBar(&painter, QRectF(rect()), m_progress, state);
    }

private:
    qreal m_progress = 0.0;
};

PDFAppContinueReadingCard::PDFAppContinueReadingCard(QWidget* parent) :
    BaseClass(parent)
{
    using Helper = PDFAppContinueBandHelper;
    using Kind = PDFComponentPainter::TextKind;

    setObjectName(QStringLiteral("readingCard"));
    PDFDeferredDeletion::connect(PDFThemeManager::getInstance(), &PDFThemeManager::themeChanged, this, qOverload<>(&PDFAppContinueReadingCard::update));

    // continue-reading: paddings 13 / 14 inside of the border, gap 14, the thumbnail 56 x 74
    QHBoxLayout* layout = new QHBoxLayout(this);
    layout->setContentsMargins(Helper::HORIZONTAL_PADDING, Helper::VERTICAL_PADDING, Helper::HORIZONTAL_PADDING, Helper::VERTICAL_PADDING);
    layout->setSpacing(14);
    m_thumbnail = new PDFPageThumbnail(PDFPageThumbnail::Size::Medium, this);
    m_thumbnail->setObjectName(QStringLiteral("readingThumbnail"));
    layout->addWidget(m_thumbnail.data(), 0, Qt::AlignVCenter);

    QWidget* texts = new QWidget(this);
    QVBoxLayout* textsLayout = Helper::createColumn(texts);
    m_name = Helper::createLabel(PDFThemeFonts::Role::BodySemiBold, PDFThemeColors::TextPrimary, Kind::FileName, "readingName", texts);
    m_meta = Helper::createLabel(PDFThemeFonts::Role::CaptionRegular, PDFThemeColors::TextTertiary, Kind::Path, "readingMeta", texts);
    textsLayout->addWidget(m_name);
    textsLayout->addWidget(m_meta);

    // action: padding 7 above, the button and the progress, gap 16
    QWidget* action = new QWidget(texts);
    QHBoxLayout* actionLayout = new QHBoxLayout(action);
    actionLayout->setContentsMargins(0, 7, 0, 0);
    actionLayout->setSpacing(16);
    m_button = PDFAppPageWidgets::createButton(tr("Continue reading"), QStringLiteral("folder-open"), true, action);
    m_button->setObjectName(QStringLiteral("continueReadingButton"));
    m_button->setFixedHeight(Helper::BUTTON_HEIGHT);
    connect(m_button.data(), &QPushButton::clicked, this, &PDFAppContinueReadingCard::continueRequested);
    actionLayout->addWidget(m_button.data());

    QWidget* progress = new QWidget(action);
    QVBoxLayout* progressLayout = PDFAppPageWidgets::createColumn(progress, 5);
    QWidget* progressTexts = new QWidget(progress);
    QHBoxLayout* progressTextsLayout = new QHBoxLayout(progressTexts);
    progressTextsLayout->setContentsMargins(0, 0, 0, 0);
    progressTextsLayout->setSpacing(8);
    m_progressText = Helper::createLabel(PDFThemeFonts::Role::CaptionSemiBold, PDFThemeColors::TextSecondary, Kind::Interface, "readingProgress", progressTexts);
    m_percent = Helper::createLabel(PDFThemeFonts::Role::CaptionRegular, PDFThemeColors::TextTertiary, Kind::Interface, "readingPercent", progressTexts);
    m_percent->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    progressTextsLayout->addWidget(m_progressText, 1);
    progressTextsLayout->addWidget(m_percent);
    progressLayout->addWidget(progressTexts);
    PDFAppContinueBandBar* bar = new PDFAppContinueBandBar(progress);
    m_bar = bar;
    progressLayout->addWidget(bar);
    actionLayout->addWidget(progress, 1, Qt::AlignVCenter);
    textsLayout->addWidget(action);
    layout->addWidget(texts, 1, Qt::AlignVCenter);
}

PDFAppContinueReadingCard::~PDFAppContinueReadingCard() = default;

void PDFAppContinueReadingCard::setFile(const PDFRecentFile& file, const QPixmap& pixmap, qint64 now)
{
    m_file = file;
    const QString name = PDFAppHomeFormat::toDisplayText(file.name);
    m_name->setText(name);
    m_meta->setText(PDFAppHomeFormat::toDisplayPath(file.folder));
    m_progressText->setText(PDFAppHomeFormat::formatReading(file));
    m_percent->setText(file.pageCount > 0 ? PDFAppHomeFormat::formatPercent(PDFComponentPainter::normalizedProgress(file.getProgress())) : QString());
    static_cast<PDFAppContinueBandBar*>(m_bar.data())->setProgress(PDFComponentPainter::normalizedProgress(file.getProgress()));
    if (m_thumbnail->getPixmap().cacheKey() != pixmap.cacheKey())
    {
        m_thumbnail->setPixmap(pixmap);
    }

    //: Name of the button Continue reading for a screen reader: Continue reading Report.pdf, Page 12 of 24
    m_button->setAccessibleName(tr("Continue reading %1, %2").arg(name, m_progressText->text()));
    updateTime(now);
}

void PDFAppContinueReadingCard::updateTime(qint64 now)
{
    m_meta->setDetail(PDFAppHomeFormat::formatTime(m_file.lastOpened, now));
}

QString PDFAppContinueReadingCard::getName() const
{
    return m_name->text();
}

QString PDFAppContinueReadingCard::getMeta() const
{
    return m_meta->getDetail().isEmpty() ? m_meta->text() : m_meta->text() + PDFComponentPainter::getDetailSeparator() + m_meta->getDetail();
}

QString PDFAppContinueReadingCard::getProgressText() const
{
    return m_progressText->text();
}

QString PDFAppContinueReadingCard::getPercentText() const
{
    return m_percent->text();
}

const QPixmap& PDFAppContinueReadingCard::getPixmap() const
{
    return m_thumbnail->getPixmap();
}

void PDFAppContinueReadingCard::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);
    PDFAppContinueBandHelper::paintCard(this, PDFThemeColors::AccentBlueBg, PDFThemeColors::AccentBlueBorder);
}

PDFAppLastSessionCard::PDFAppLastSessionCard(QWidget* parent) :
    BaseClass(parent)
{
    using Helper = PDFAppContinueBandHelper;
    using Kind = PDFComponentPainter::TextKind;

    setObjectName(QStringLiteral("sessionCard"));
    PDFDeferredDeletion::connect(PDFThemeManager::getInstance(), &PDFThemeManager::themeChanged, this, qOverload<>(&PDFAppLastSessionCard::update));

    // last-session: the badge with the texts at the top, the time and Restore at the bottom
    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->setContentsMargins(Helper::HORIZONTAL_PADDING, Helper::VERTICAL_PADDING, Helper::HORIZONTAL_PADDING, Helper::VERTICAL_PADDING);
    layout->setSpacing(10);

    QHBoxLayout* top = new QHBoxLayout();
    top->setSpacing(Helper::BADGE_GAP);
    PDFIconBadge* icon = new PDFIconBadge(QStringLiteral("rotate-ccw"), 32, 16, this);
    icon->setColors(PDFThemeColors::AccentBlueBg, PDFThemeColors::AccentBlueIcon);
    top->addWidget(icon, 0, Qt::AlignVCenter);
    QWidget* texts = new QWidget(this);
    QVBoxLayout* textsLayout = Helper::createColumn(texts);
    PDFAppElidedLabel* name = Helper::createLabel(PDFThemeFonts::Role::BodySemiBold, PDFThemeColors::TextPrimary, Kind::Interface, "sessionCardName", texts);
    name->setText(tr("Last session"));
    m_documents = Helper::createLabel(PDFThemeFonts::Role::CaptionRegular, PDFThemeColors::TextTertiary, Kind::Interface, "sessionCardDocuments", texts);
    textsLayout->addWidget(name);
    textsLayout->addWidget(m_documents);
    top->addWidget(texts, 1, Qt::AlignVCenter);
    m_moreButton = new PDFMoreButton(this);
    m_moreButton->setObjectName(QStringLiteral("olderSessionsButton"));
    m_moreButton->setAccessibleName(tr("Older sessions"));
    m_moreButton->setToolTip(tr("Older sessions"));
    m_moreButton->hide();
    top->addWidget(m_moreButton, 0, Qt::AlignTop);
    layout->addLayout(top);
    layout->addStretch(1);

    QHBoxLayout* action = new QHBoxLayout();
    action->setSpacing(Helper::ACTION_GAP);
    m_time = Helper::createLabel(PDFThemeFonts::Role::CaptionRegular, PDFThemeColors::TextTertiary, Kind::Interface, "sessionCardTime", this);
    action->addWidget(m_time, 1, Qt::AlignVCenter);
    m_button = PDFAppPageWidgets::createButton(tr("Restore"), QString(), false, this);
    m_button->setObjectName(QStringLiteral("restoreSessionButton"));
    m_button->setFixedHeight(Helper::BUTTON_HEIGHT);
    connect(m_button.data(), &QPushButton::clicked, this, &PDFAppLastSessionCard::onRestoreClicked);
    action->addWidget(m_button);
    layout->addLayout(action);
}

PDFAppLastSessionCard::~PDFAppLastSessionCard() = default;

void PDFAppLastSessionCard::setSession(const PDFSession& session, const std::vector<PDFSession>& olderSessions, qint64 now)
{
    bool isSameMenu = m_olderSessions.size() == olderSessions.size();
    for (size_t i = 0; isSameMenu && i < olderSessions.size(); ++i)
    {
        isSameMenu = m_olderSessions[i].id == olderSessions[i].id && m_olderSessions[i].documentCount == olderSessions[i].documentCount && m_olderSessions[i].saved == olderSessions[i].saved;
    }

    m_session = session;
    m_olderSessions = olderSessions;
    m_documents->setText(PDFAppHomeFormat::formatDocumentCount(session.documentCount));
    if (!isSameMenu)
    {
        // An open menu closes, its sessions have changed
        m_moreButton->setMenu(nullptr);
        PDFDeferredDeletion::retire(m_menu.data());
        m_menu = nullptr;
        if (!m_olderSessions.empty())
        {
            m_menu = new QMenu(this);
            m_menu->setObjectName(QStringLiteral("olderSessionsMenu"));
            for (const PDFSession& olderSession : m_olderSessions)
            {
                QAction* menuAction = m_menu->addAction(PDFThemeIcons::getIcon(QStringLiteral("rotate-ccw")), QString());
                menuAction->setData(olderSession.id);
                connect(menuAction, &QAction::triggered, this, &PDFAppLastSessionCard::onMenuActionTriggered);
            }
            m_moreButton->setMenu(m_menu);
        }
        m_moreButton->setVisible(m_menu != nullptr);
    }
    updateTime(now);
}

void PDFAppLastSessionCard::updateTime(qint64 now)
{
    m_time->setText(PDFAppHomeFormat::formatTime(m_session.saved, now));

    //: Name of the button Restore for a screen reader: Restore last session, 10 documents, Yesterday 21:09
    m_button->setAccessibleName(tr("Restore last session, %1, %2").arg(m_documents->text(), PDFAppHomeFormat::formatTime(m_session.saved, now, PDFAppLocale::RecentTimeUse::InSentence)));

    const QList<QAction*> actions = m_menu ? m_menu->actions() : QList<QAction*>();
    for (size_t i = 0; i < m_olderSessions.size() && qsizetype(i) < actions.size(); ++i)
    {
        //: Item of the menu of the older sessions: Restore 3 documents, Sep 16, 2026
        actions[qsizetype(i)]->setText(tr("Restore %1, %2").arg(PDFAppHomeFormat::formatDocumentCount(m_olderSessions[i].documentCount),
                                                                PDFAppHomeFormat::formatTime(m_olderSessions[i].saved, now, PDFAppLocale::RecentTimeUse::InSentence)));
    }
}

QString PDFAppLastSessionCard::getDocumentsText() const
{
    return m_documents->text();
}

QString PDFAppLastSessionCard::getTimeText() const
{
    return m_time->text();
}

void PDFAppLastSessionCard::onRestoreClicked()
{
    Q_EMIT restoreRequested(m_session.id);
}

void PDFAppLastSessionCard::onMenuActionTriggered()
{
    // From the event loop: the menu reads itself after its signal, the restore may delete the page
    if (const QAction* action = qobject_cast<const QAction*>(sender()))
    {
        QMetaObject::invokeMethod(this, &PDFAppLastSessionCard::requestRestore, Qt::QueuedConnection, action->data().toLongLong());
    }
}

void PDFAppLastSessionCard::requestRestore(qint64 sessionId)
{
    Q_EMIT restoreRequested(sessionId);
}

void PDFAppLastSessionCard::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);
    PDFAppContinueBandHelper::paintCard(this, PDFThemeColors::BgSurface, PDFThemeColors::BorderDefault);
}

PDFAppWorkspaceCard::PDFAppWorkspaceCard(QWidget* parent) :
    BaseClass(parent)
{
    setObjectName(QStringLiteral("workspaceCard"));
}

PDFAppWorkspaceCard::~PDFAppWorkspaceCard() = default;

void PDFAppWorkspaceCard::setWorkspace(const PDFWorkspace& workspace, qint64 now)
{
    m_workspace = workspace;
    m_documents = PDFAppHomeFormat::formatDocumentCount(workspace.documentCount);
    setText(PDFAppHomeFormat::toDisplayText(workspace.name));
    updateTime(now);
}

void PDFAppWorkspaceCard::updateTime(qint64 now)
{
    const qint64 time = PDFAppContinueBandHelper::getUseTime(m_workspace);
    m_time = PDFAppHomeFormat::formatTime(time, now);

    //: Name of the card of a workspace for a screen reader: Open workspace Taxes, 4 documents, Yesterday 16:15
    setAccessibleName(tr("Open workspace %1, %2, %3").arg(text(), m_documents, PDFAppHomeFormat::formatTime(time, now, PDFAppLocale::RecentTimeUse::InSentence)));
    update();
}

void PDFAppWorkspaceCard::paintContent(QPainter* painter, const QRect& rect, const PDFComponentPainter::State& state) const
{
    using Helper = PDFAppContinueBandHelper;
    using Kind = PDFComponentPainter::TextKind;

    PDFStylePainterGuard guard(painter);
    painter->setRenderHint(QPainter::Antialiasing);
    const PDFComponentPainter::DirectionGuard directionGuard(painter, state);

    // The surface of a card: the overlay of the pointer over bg/surface, border/strong under
    // the pointer; the ring of the focus replaces the border (as Pinned card)
    const QRectF box(rect);
    const PDFStylePainter::Radii radii(Helper::CARD_RADIUS);
    PDFStylePainter::fill(painter, box, radii, PDFThemeColors::BgSurface);
    const bool isPointer = state.isHovered() || state.isPressed();
    if (isPointer)
    {
        PDFStylePainter::fill(painter, box, radii, state.isPressed() ? PDFThemeColors::BgPressed : PDFThemeColors::BgHover);
    }
    if (!getBorderState(state).hasFocusRing())
    {
        PDFStylePainter::strokeInside(painter, box, radii, isPointer ? PDFThemeColors::BorderStrong : PDFThemeColors::BorderDefault);
    }

    // top: the badge of the workspaces, the name and the count; action: the time and the chevron
    const QRectF content = box.adjusted(Helper::HORIZONTAL_PADDING, Helper::VERTICAL_PADDING, -Helper::HORIZONTAL_PADDING, -Helper::VERTICAL_PADDING);
    const PDFComponentPainter::ToolBadge badge{ QStringLiteral("layers"), PDFAccentHue::Violet, PDFComponentPainter::BadgeSize::Medium };
    const qreal diameter = PDFComponentPainter::getBadgeDiameter(badge.size);
    PDFComponentPainter::paintToolBadge(painter, state.visualRect(box, QRectF(content.left(), content.top(), diameter, diameter)), badge, state);

    const QFont nameFont = PDFThemeFonts::getFont(PDFThemeFonts::Role::BodySemiBold);
    const QFont smallFont = PDFThemeFonts::getFont(PDFThemeFonts::Role::CaptionRegular);
    constexpr qreal nameHeight = Helper::NAME_LINE;
    constexpr qreal smallHeight = Helper::CAPTION_LINE;
    const qreal textLeft = content.left() + diameter + Helper::BADGE_GAP;
    const qreal textWidth = qMax<qreal>(0.0, content.right() - textLeft);
    const qreal textTop = content.top() + qRound((diameter - nameHeight - Helper::TEXT_SPACING - smallHeight) / 2.0);
    PDFComponentPainter::drawElidedText(painter, state, state.visualRect(box, QRectF(textLeft, textTop, textWidth, nameHeight)), text(), nameFont, PDFThemeColors::TextPrimary, Kind::Data);
    PDFComponentPainter::drawElidedText(painter, state, state.visualRect(box, QRectF(textLeft, textTop + nameHeight + Helper::TEXT_SPACING, textWidth, smallHeight)), m_documents, smallFont,
                                        PDFThemeColors::TextTertiary, Kind::Interface);

    const QRectF action(content.left(), content.bottom() - Helper::BUTTON_HEIGHT, content.width(), Helper::BUTTON_HEIGHT);
    const QRectF chevron(action.right() - Helper::CHEVRON, action.top() + (action.height() - Helper::CHEVRON) / 2.0, Helper::CHEVRON, Helper::CHEVRON);
    const QRectF time(action.left(), action.top() + qRound((action.height() - smallHeight) / 2.0), qMax<qreal>(0.0, chevron.left() - Helper::ACTION_GAP - action.left()), smallHeight);
    PDFComponentPainter::drawElidedText(painter, state, state.visualRect(box, time), m_time, smallFont, PDFThemeColors::TextTertiary, Kind::Interface);
    PDFStylePainter::icon(painter, state.visualRect(box, chevron), state.isRightToLeft() ? QStringLiteral("chevron-left") : QStringLiteral("chevron-right"), PDFThemeColors::IconDefault);
}

QSize PDFAppWorkspaceCard::getContentSizeHint() const
{
    return QSize(224, PDFAppContinueBand::CARD_HEIGHT);
}

QSize PDFAppWorkspaceCard::getContentMinimumSizeHint() const
{
    return QSize(120, PDFAppContinueBand::CARD_HEIGHT);
}

PDFAppContinueBand::PDFAppContinueBand(int minimumColumnWidth, int maximumColumns, int spacing, PDFTextLink* link, QWidget* parent) :
    BaseClass(parent),
    m_link(link)
{
    setObjectName(QStringLiteral("continueBand"));

    // continue-section: the title Bold 16 with the link, the cards on the columns of the tiles
    QVBoxLayout* layout = PDFAppPageWidgets::createColumn(this, TITLE_GAP);
    QHBoxLayout* header = new QHBoxLayout();
    header->setSpacing(12);
    PDFAppParagraph* title = PDFAppPageWidgets::createText(tr("Continue"), PDFThemeFonts::getFont(QFont::Bold, 16), TITLE_HEIGHT, PDFThemeColors::TextPrimary, this);
    title->setObjectName(QStringLiteral("continueTitle"));
    header->addWidget(title, 1);
    if (m_link)
    {
        m_link->setParent(this);
        m_link->setObjectName(QStringLiteral("allWorkspaces"));
        header->addWidget(m_link, 0, Qt::AlignVCenter);
    }
    layout->addLayout(header);

    m_row = new PDFAppCardRow(minimumColumnWidth, maximumColumns, spacing, CARD_HEIGHT, this);
    m_row->setObjectName(QStringLiteral("continueCards"));
    m_readingCard = new PDFAppContinueReadingCard(m_row);
    m_row->addCard(m_readingCard, 2);
    connect(m_readingCard.data(), &PDFAppContinueReadingCard::continueRequested, this, &PDFAppContinueBand::continueRequested);
    m_sessionCard = new PDFAppLastSessionCard(m_row);
    m_row->addCard(m_sessionCard, 1);
    connect(m_sessionCard.data(), &PDFAppLastSessionCard::restoreRequested, this, &PDFAppContinueBand::restoreRequested);
    for (int i = 0; i < MAXIMUM_WORKSPACES; ++i)
    {
        PDFAppWorkspaceCard* card = new PDFAppWorkspaceCard(m_row);
        m_row->addCard(card, 1);
        connect(card, &PDFAppWorkspaceCard::clicked, this, &PDFAppContinueBand::onWorkspaceClicked);
        m_workspaceCards << card;
    }
    layout->addWidget(m_row);
    hide();
}

PDFAppContinueBand::~PDFAppContinueBand() = default;

void PDFAppContinueBand::setContent(const Content& content, qint64 now)
{
    m_row->setCardPresent(m_readingCard, content.file.has_value());
    if (content.file)
    {
        m_readingCard->setFile(*content.file, content.pixmap, now);
    }

    // The newest session of more documents; a session of one document is Continue reading.
    // The menu has the sessions before it.
    size_t index = 0;
    while (index < content.sessions.size() && content.sessions[index].documentCount < 2)
    {
        ++index;
    }
    const bool hasSession = index < content.sessions.size();
    m_row->setCardPresent(m_sessionCard, hasSession);
    if (hasSession)
    {
        m_sessionCard->setSession(content.sessions[index], std::vector<PDFSession>(content.sessions.begin() + std::ptrdiff_t(index) + 1, content.sessions.end()), now);
    }

    for (qsizetype i = 0; i < m_workspaceCards.size(); ++i)
    {
        const bool hasWorkspace = size_t(i) < content.workspaces.size();
        m_row->setCardPresent(m_workspaceCards[i], hasWorkspace);
        if (hasWorkspace)
        {
            m_workspaceCards[i]->setWorkspace(content.workspaces[size_t(i)], now);
        }
    }
    if (m_link)
    {
        m_link->setVisible(!content.workspaces.empty());
    }

    m_hasContent = content.file || hasSession || !content.workspaces.empty();
    setVisible(m_hasContent);
}

void PDFAppContinueBand::updateTimes(qint64 now)
{
    m_readingCard->updateTime(now);
    m_sessionCard->updateTime(now);
    for (const QPointer<PDFAppWorkspaceCard>& card : std::as_const(m_workspaceCards))
    {
        card->updateTime(now);
    }
}

QList<PDFAppWorkspaceCard*> PDFAppContinueBand::getWorkspaceCards() const
{
    QList<PDFAppWorkspaceCard*> cards;
    for (const QPointer<PDFAppWorkspaceCard>& card : m_workspaceCards)
    {
        cards << card.data();
    }
    return cards;
}

void PDFAppContinueBand::onWorkspaceClicked()
{
    // The cards do not identify themselves in the signal
    if (const PDFAppWorkspaceCard* card = qobject_cast<const PDFAppWorkspaceCard*>(sender()))
    {
        Q_EMIT workspaceRequested(card->getWorkspaceId());
    }
}

}   // namespace pdf

#include "moc_pdfappcontinueband.cpp"
