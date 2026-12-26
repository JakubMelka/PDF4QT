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

#ifndef PDFAPPCONTINUEBAND_H
#define PDFAPPCONTINUEBAND_H

#include "pdfappglobal.h"
#include "pdfapphomewidgets.h"
#include "pdfapppagelayout.h"
#include "pdfrecentrepository.h"
#include "pdfsessionrepository.h"
#include "pdfworkspacerepository.h"

#include "pdfcomponentbuttons.h"
#include "pdfcomponentcards.h"

#include <QMenu>
#include <QPixmap>
#include <QPointer>
#include <QPushButton>
#include <QWidget>

#include <optional>
#include <vector>

namespace pdf
{

/// Continue reading, the first card of Continue on Home (1921:16251): the thumbnail of
/// the first page, the name, the folder with the time of the opening, the main button of
/// the band and the reading progress.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppContinueReadingCard : public QWidget
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    explicit PDFAppContinueReadingCard(QWidget* parent = nullptr);
    virtual ~PDFAppContinueReadingCard() override;

    void setFile(const PDFRecentFile& file, const QPixmap& pixmap, qint64 now);
    const PDFRecentFile& getFile() const { return m_file; }
    void updateTime(qint64 now);

    QString getName() const;
    QString getMeta() const;            ///< "C:\Reports · Today 10:24" without the elision
    QString getProgressText() const;    ///< "Page 12 of 24"
    QString getPercentText() const;     ///< "50 %", empty for an unknown page count
    const QPixmap& getPixmap() const;
    QPushButton* getContinueButton() const { return m_button; }

Q_SIGNALS:
    void continueRequested();

protected:
    virtual void paintEvent(QPaintEvent* event) override;

private:
    PDFRecentFile m_file;
    QPointer<PDFPageThumbnail> m_thumbnail;
    QPointer<PDFAppElidedLabel> m_name;
    QPointer<PDFAppElidedLabel> m_meta;
    QPointer<PDFAppElidedLabel> m_progressText;
    QPointer<PDFAppElidedLabel> m_percent;
    QPointer<QWidget> m_bar;
    QPointer<QPushButton> m_button;
};

/// Last session, the second card of Continue on Home (1921:16275): the count of the
/// documents, the time and Restore. With older sessions it has a menu button, which
/// restores one of them (not drawn: the menu button of a workspace row).
class PDF4QTLIBAPPSHARED_EXPORT PDFAppLastSessionCard : public QWidget
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    explicit PDFAppLastSessionCard(QWidget* parent = nullptr);
    virtual ~PDFAppLastSessionCard() override;

    /// Shows the session; \p olderSessions are in the menu
    void setSession(const PDFSession& session, const std::vector<PDFSession>& olderSessions, qint64 now);
    qint64 getSessionId() const { return m_session.id; }
    void updateTime(qint64 now);

    QString getDocumentsText() const;
    QString getTimeText() const;
    QPushButton* getRestoreButton() const { return m_button; }
    PDFMoreButton* getMenuButton() const { return m_moreButton; }

    /// Menu of the older sessions (nullptr = none)
    QMenu* getMenu() const { return m_menu; }

Q_SIGNALS:
    void restoreRequested(qint64 sessionId);

protected:
    virtual void paintEvent(QPaintEvent* event) override;

private:
    void onRestoreClicked();
    void onMenuActionTriggered();
    void requestRestore(qint64 sessionId);

    PDFSession m_session;
    std::vector<PDFSession> m_olderSessions;
    QPointer<PDFAppElidedLabel> m_documents;
    QPointer<PDFAppElidedLabel> m_time;
    QPointer<QPushButton> m_button;
    QPointer<PDFMoreButton> m_moreButton;
    QPointer<QMenu> m_menu;
};

/// Workspace, a card of Continue on Home (1921:16290): the name, the count of the
/// documents and the time of the last use; the whole card is a button, which opens it.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppWorkspaceCard : public PDFCardButton
{
    Q_OBJECT

private:
    using BaseClass = PDFCardButton;

public:
    explicit PDFAppWorkspaceCard(QWidget* parent = nullptr);
    virtual ~PDFAppWorkspaceCard() override;

    void setWorkspace(const PDFWorkspace& workspace, qint64 now);
    qint64 getWorkspaceId() const { return m_workspace.id; }
    void updateTime(qint64 now);

    QString getDocumentsText() const { return m_documents; }
    QString getTimeText() const { return m_time; }

protected:
    virtual void paintContent(QPainter* painter, const QRect& rect, const PDFComponentPainter::State& state) const override;
    virtual QSize getContentSizeHint() const override;
    virtual QSize getContentMinimumSizeHint() const override;

private:
    PDFWorkspace m_workspace;
    QString m_documents;
    QString m_time;
};

/// Continue, the first section of Home (pdf4qt-home-continue 1921:15770 and its states):
/// one row on the columns of Quick Actions with the last read document (two columns),
/// the last session and at most two workspaces. A narrow
/// row leaves the cards out from the end, the reading card always stays. Without anything
/// to continue the band is hidden, Home then looks as for a new user.
///
/// Ownership: the cards are created once and changed in place, so a refresh never deletes
/// a card, which the user is clicking; only the menu of the older sessions is retired. The
/// signals are emitted last (the page may be deleted by the opening).
class PDF4QTLIBAPPSHARED_EXPORT PDFAppContinueBand : public QWidget
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    /// Workspaces shown by the band
    static constexpr int MAXIMUM_WORKSPACES = 2;

    /// Height of a card
    static constexpr int CARD_HEIGHT = 102;

    /// Height of the title and the gap below it
    static constexpr int TITLE_HEIGHT = 19;
    static constexpr int TITLE_GAP = 8;

    /// \p link is the text link All workspaces (the band takes it over)
    explicit PDFAppContinueBand(int minimumColumnWidth, int maximumColumns, int spacing, PDFTextLink* link, QWidget* parent = nullptr);
    virtual ~PDFAppContinueBand() override;

    /// Content of the band
    struct Content
    {
        std::optional<PDFRecentFile> file;      ///< Continue reading
        QPixmap pixmap;                         ///< Thumbnail of the file
        std::vector<PDFSession> sessions;       ///< Ended sessions, the newest first
        std::vector<PDFWorkspace> workspaces;   ///< Workspaces, the last used first
    };

    void setContent(const Content& content, qint64 now);

    /// Formats the times against \p now again
    void updateTimes(qint64 now);

    /// The band has something to continue
    bool hasContent() const { return m_hasContent; }

    PDFAppContinueReadingCard* getReadingCard() const { return m_readingCard; }
    PDFAppLastSessionCard* getSessionCard() const { return m_sessionCard; }
    QList<PDFAppWorkspaceCard*> getWorkspaceCards() const;
    PDFTextLink* getWorkspacesLink() const { return m_link; }
    PDFAppCardRow* getRow() const { return m_row; }

Q_SIGNALS:
    void continueRequested();
    void restoreRequested(qint64 sessionId);
    void workspaceRequested(qint64 workspaceId);

private:
    void onWorkspaceClicked();

    QPointer<PDFTextLink> m_link;
    QPointer<PDFAppCardRow> m_row;
    QPointer<PDFAppContinueReadingCard> m_readingCard;
    QPointer<PDFAppLastSessionCard> m_sessionCard;
    QList<QPointer<PDFAppWorkspaceCard>> m_workspaceCards;
    bool m_hasContent = false;
};

}   // namespace pdf

#endif // PDFAPPCONTINUEBAND_H
