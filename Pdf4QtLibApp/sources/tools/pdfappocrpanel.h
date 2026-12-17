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

#ifndef PDFAPPOCRPANEL_H
#define PDFAPPOCRPANEL_H

#include "pdfappglobal.h"
#include "pdfappocrcontributions.h"
#include "pdfapptoolpanelparts.h"
#include "pdffluentwidgets.h"
#include "pdfsidetabrow.h"

#include <QPointer>
#include <QPushButton>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <QWidget>

#include <map>
#include <vector>

namespace pdf
{

class PDFAppOcrWorkspace;

/// THE RIGHT PANEL OF RECOGNIZE TEXT (a part of the page; frame convert-ocr, sidebar-right). The
/// widget fills the side panel of the shell (a vertical stretch), so its tab row stays pinned and
/// only the content under it scrolls.
///
/// Top to bottom:
///  1. THE TAB ROW (PDFSideTabRow): "Settings" · "Review" · "Find". Review and Find are HIDDEN
///     while their feature is not built (ReviewTab, FindTab - stage O3; the rule of
///     PDFAppOcrFeatures); once built they are enabled when the state has a result, and before
///     the first result a disabled tab says "Review – available after the recognition" (frame
///     convert-ocr-tabs-tooltip). A row with one shown tab is hidden.
///  2. THE PAGE OF THE TAB. Review and Find: an empty widget with a vertical layout
///     (getTabPage), which stage O3 fills from its own files by a tool contribution
///     (PDFAppOcrToolContribution: attach / attachPanel).
///  3. Settings:
///     a. THE CARD SLOT - one card at a time (setCard: the progress card, a callout, the result
///        card of the stages O2 - O4). The previous card is retired FROM THE EVENT LOOP (hidden
///        at once): setCard may be called from a slot of a signal of the old card itself (its
///        button starts what replaces it). The notice of an installation without an engine
///        (frame convert-ocr-no-engine) is the panel's own and is shown while the workspace has no
///        engine and no other card is set; its button "Open Project…" belongs to the feature
///        ProjectMenu (hidden until stage O4 builds it and connects it: getOpenProjectButton);
///     b. getAgainSlot(): the place of "Recognize Again (45 Pages)" and its note - the feature
///        Recognition, stage O2;
///     c. THE SECOND LEVEL (PDFSegmentedControl) "Recognition · Image · Output" and the section
///        under it. A section exists when its feature is built (getSectionFeature:
///        RecognitionCard, ImageSection, OutputSection) AND the contributions of its slot
///        (PDFAppOcrContributions::getSection; each a block of a stage) gave a block; the second
///        level is shown from two sections on.
///
/// The panel follows PDFAppOcrWorkspace::changed (a foreign sender: PDFDeferredDeletion::connect).
/// Signals: none.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrPanelPart : public QWidget
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    enum Tab
    {
        TabSettings = 0,
        TabReview = 1,
        TabFind = 2
    };

    static constexpr int TAB_COUNT = 3;
    static constexpr int TAB_ROW_BOTTOM = 8;    ///< Under the tab row
    static constexpr int ITEM_GAP = 8;          ///< Between the items of the Settings tab

    explicit PDFAppOcrPanelPart(PDFAppOcrWorkspace* workspace, QWidget* parent);
    virtual ~PDFAppOcrPanelPart() override;

    /// Declares the features this part builds (PanelTabs, NoEngineNotice)
    static void registerPart();

    static QString getTabText(int tab);
    static QString getTabIconName(int tab);

    /// "Review – available after the recognition"
    static QString getTabUnavailableText(int tab);

    static QString getSectionText(PDFAppOcrSectionSlot slot);

    /// The feature of a section (a section of a feature, which is not built, does not exist)
    static PDFAppOcrFeature getSectionFeature(PDFAppOcrSectionSlot slot);

    // ------------------------------------------------------------------ the tabs

    PDFSideTabRow* getTabRow() const { return m_tabRow.data(); }
    int getCurrentTab() const;

    /// \returns false for a disabled tab (nothing changes)
    bool setCurrentTab(int tab);

    /// The page of a tab (the layout of Review and Find is empty until stage O3)
    QWidget* getTabPage(int tab) const;

    // ------------------------------------------------------------------ the card slot

    /// Puts a card into the slot (the panel becomes its parent); the previous one is hidden now and
    /// retired from the event loop (PDFDeferredDeletion::retireLater - safe from a slot of the old
    /// card). nullptr empties the slot.
    void setCard(QWidget* card);
    QWidget* getCard() const { return m_card.data(); }

    PDFAppToolCallout* getNoEngineNotice() const { return m_noEngineNotice.data(); }
    QPushButton* getOpenProjectButton() const { return m_openProjectButton.data(); }

    QWidget* getAgainSlot() const { return m_againSlot.data(); }

    // ------------------------------------------------------------------ the second level

    PDFSegmentedControl* getSectionControl() const { return m_sectionControl.data(); }

    /// The sections that have a block, in their order
    const std::vector<PDFAppOcrSectionSlot>& getSections() const { return m_sections; }

    /// The widget of a section; nullptr for a section without a block
    QWidget* getSection(PDFAppOcrSectionSlot slot) const;

private:
    void onTabChosen(int tab);
    void onSectionChosen(int index);
    void onWorkspaceChanged();

    void createSettingsPage(QWidget* page, QVBoxLayout* layout);
    void updateState();

    QPointer<PDFAppOcrWorkspace> m_workspace;
    QPointer<PDFSideTabRow> m_tabRow;
    QPointer<QStackedWidget> m_tabStack;
    QPointer<QVBoxLayout> m_cardLayout;
    QPointer<QWidget> m_card;
    QPointer<PDFAppToolCallout> m_noEngineNotice;
    QPointer<QPushButton> m_openProjectButton;
    QPointer<QWidget> m_againSlot;
    QPointer<PDFSegmentedControl> m_sectionControl;
    QPointer<QStackedWidget> m_sectionStack;
    std::vector<PDFAppOcrSectionSlot> m_sections;
    std::map<PDFAppOcrSectionSlot, QPointer<QWidget>> m_sectionWidgets;
};

}   // namespace pdf

#endif // PDFAPPOCRPANEL_H
