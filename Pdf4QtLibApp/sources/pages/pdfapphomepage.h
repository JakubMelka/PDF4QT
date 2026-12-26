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

#ifndef PDFAPPHOMEPAGE_H
#define PDFAPPHOMEPAGE_H

#include "pdfappglobal.h"
#include "pdfapphomebasepage.h"
#include "pdfapphomewidgets.h"
#include "pdfappcontinueband.h"

#include <QPointer>

#include <vector>

class QVBoxLayout;

namespace pdf
{

class PDFLinkRow;
class PDFQuickActionTile;
class PDFRecentFileRow;
class PDFRecentToolRow;

/// Page Home /home (pdf4qt-home 28:4, pdf4qt-home-continue 1921:15770): Continue
/// (PDFAppContinueBand: the last read document, the last session and two workspaces;
/// hidden when there is nothing to continue), Quick Actions (tiles of the tools of the
/// catalog, Open PDF and All Tools), Recent Files (the five last files with
/// their menus, a missing file "No longer exists", the compact drop zone), Learn &
/// Support (Getting Started, User Manual, Video Tutorials, Report Issue, Discuss on
/// GitHub, Become a Sponsor) and Recent Tools (the five last used tools of tool_usage). The three
/// columns are below each other in a narrow window.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppHomePage : public PDFAppHomeBasePage
{
    Q_OBJECT

private:
    using BaseClass = PDFAppHomeBasePage;

public:
    /// Recent files and recent tools shown by the page
    static constexpr int MAXIMUM_RECENT_FILES = 5;
    static constexpr int MAXIMUM_RECENT_TOOLS = 5;

    explicit PDFAppHomePage(PDFAppContext* context, QWidget* parent = nullptr);
    virtual ~PDFAppHomePage() override;

    virtual bool setRoute(const PDFAppRoute& route) override;
    virtual QString getTitle() const override;
    virtual QString getHeaderTitle() const override;
    virtual QString getHeaderSubtitle() const override;
    virtual QString getHeaderSubtitleAccent() const override;

    /// Tool ids of the quick actions in their order (Open PDF and All Tools are not tools)
    static QStringList getQuickActionToolIds();

    /// Gaps between the sections, below the title of a section and between the tiles
    static constexpr int SECTION_GAP = 20;
    static constexpr int TITLE_GAP = 8;
    static constexpr int TILE_GAP = 10;

    /// Description of the tile of a tool: the description of the catalog, unless the
    /// tile has a shorter one (three lines of the title and the description fit into
    /// a tile 224 x 72)
    static QString getQuickActionDescription(const QString& toolId, const QString& catalogDescription);

    // Parts of the page (tests)
    PDFAppContinueBand* getContinueBand() const { return m_continueBand; }
    QList<PDFQuickActionTile*> getQuickActionTiles() const;
    QList<PDFRecentFileRow*> getRecentFileRows() const;
    QList<PDFLinkRow*> getLearnRows() const;
    QList<PDFRecentToolRow*> getRecentToolRows() const;
    PDFAppDropZone* getDropZone() const { return m_dropZone; }
    PDFAppColumns* getColumns() const { return m_columns; }
    QWidget* getRecentFilesCard() const { return m_recentFilesCard; }
    QWidget* getRecentToolsCard() const { return m_recentToolsCard; }
    QWidget* getLearnCard() const { return m_learnCard; }
    QWidget* getTilesGrid() const { return m_tiles; }
    PDFAppEmptyState* getRecentToolsEmptyState() const { return m_recentToolsEmpty; }
    PDFAppEmptyState* getRecentFilesEmptyState() const { return m_recentFilesEmpty; }

protected:
    virtual void refresh() override;
    virtual bool isTopicRelevant(const QString& topic) const override;
    virtual void onPathInfoChanged(const QString& path) override;
    virtual void updateTimeTexts(qint64 now) override;

private:
    QWidget* createContinue(QWidget* parent);
    void refreshContinue();
    void onContinueRequested();
    QWidget* createQuickActions(QWidget* parent);
    QWidget* createRecentFiles(QWidget* parent);
    QWidget* createLearn(QWidget* parent);
    QWidget* createRecentTools(QWidget* parent);
    void refreshRecentFiles();
    void refreshRecentTools();
    void updateFileStatus(PDFRecentFileRow* row);

    /// The second line of the row Video Tutorials: what the page Support shows now (PDFSupportVideoCatalog::isOffered)
    void updateVideoRow();

    void onSettingChanged(const QString& topic, const QString& key);
    void onTileClicked();
    void onRecentFileClicked();
    void onRecentToolClicked();

    QPointer<PDFAppContinueBand> m_continueBand;
    QPointer<PDFAppColumns> m_columns;
    QPointer<QWidget> m_tiles;
    QList<QPointer<PDFQuickActionTile>> m_quickActionTiles;
    QPointer<QWidget> m_recentFilesCard;
    QPointer<QVBoxLayout> m_recentFilesLayout;
    QList<QPointer<PDFRecentFileRow>> m_recentFileRows;
    QPointer<PDFAppEmptyState> m_recentFilesEmpty;
    QPointer<PDFAppDropZone> m_dropZone;
    QPointer<QWidget> m_learnCard;
    QList<QPointer<PDFLinkRow>> m_learnRows;
    QPointer<PDFLinkRow> m_videoRow;
    QPointer<QWidget> m_recentToolsCard;
    QPointer<QVBoxLayout> m_recentToolsLayout;
    QList<QPointer<PDFRecentToolRow>> m_recentToolRows;
    QPointer<PDFAppEmptyState> m_recentToolsEmpty;
    QString m_recentFilesSignature;
    QString m_recentToolsSignature;
};

/// Factory of the page Home
class PDF4QTLIBAPPSHARED_EXPORT PDFAppHomePageFactory : public PDFAppPageFactory
{
public:
    virtual PDFAppPage* createPage(PDFAppContext* context, QWidget* parent) const override;
};

}   // namespace pdf

#endif // PDFAPPHOMEPAGE_H
