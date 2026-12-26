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

#include "pdfappocrfind.h"
#include "pdfapplocale.h"
#include "pdfappocrfeatures.h"
#include "pdfappocrworkspace.h"
#include "pdfapppagelayout.h"
#include "pdfapptoolpanelbuilder.h"
#include "pdfapptoolpanelparts.h"
#include "pdfdeferreddeletion.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrreviewedits.h"
#include "pdfthemeiconengine.h"
#include "pdfwidgetstyleproperties.h"

#include <QBoxLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QVBoxLayout>

#include <algorithm>
#include <iterator>
#include <limits>
#include <utility>

namespace pdf
{

/// Helpers of the tab Find
class PDFAppOcrFindPartHelper
{
public:
    PDFAppOcrFindPartHelper() = delete;

    /// A field with its label above it (frame convert-ocr-find: "Find", "Replace")
    static QWidget* createTextField(const QString& label, PDFLineEdit* field, QWidget* parent)
    {
        QWidget* widget = new QWidget(parent);
        QVBoxLayout* layout = new QVBoxLayout(widget);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(PDFAppToolPanelBuilder::LABEL_GAP);
        layout->addWidget(new PDFLabel(label, PDFThemeFonts::Role::Body, PDFThemeColors::TextPrimary, widget));
        field->setParent(widget);
        field->setAccessibleName(label);
        layout->addWidget(field);
        return widget;
    }

    /// A label of a text of the document: it shows the text, but nothing of it can be selected,
    /// copied or dragged (the permission CopyContent, decision D)
    static PDFLabel* createDocumentTextLabel(const QString& text, PDFThemeFonts::Role role, PDFThemeColors::Color color, QWidget* parent)
    {
        PDFLabel* label = new PDFLabel(text, role, color, parent);
        label->setTextInteractionFlags(Qt::NoTextInteraction);
        label->setContextMenuPolicy(Qt::NoContextMenu);
        return label;
    }

    /// The order of the stops: the place of the first word in the reading order of the page
    static bool isStopBefore(const PDFAppOcrFindStop& left, const PDFAppOcrFindStop& right)
    {
        return left.wordIndex < right.wordIndex;
    }

    /// The scope of a value of the list (an unknown value is the current page)
    static PDFAppOcrFindScope getScope(int value)
    {
        switch (value)
        {
            case int(PDFAppOcrFindScope::CheckedPages):
                return PDFAppOcrFindScope::CheckedPages;
            case int(PDFAppOcrFindScope::AllResults):
                return PDFAppOcrFindScope::AllResults;
            default:
                break;
        }
        return PDFAppOcrFindScope::CurrentPage;
    }

    /// The reasons of the pages left out (distinct texts, at most MAXIMUM_LEFT_OUT; the stop and the
    /// write give every page the same reason)
    static QStringList getLeftOutReasons(const PDFOCRReviewEdits& edits, const std::vector<PDFInteger>& leftOutPages)
    {
        QStringList reasons;
        for (const PDFInteger pageIndex : leftOutPages)
        {
            if (reasons.size() >= PDFAppOcrFindPart::MAXIMUM_LEFT_OUT)
            {
                break;
            }

            const QString reason = edits.getPageEditGuard(pageIndex).reason;
            if (!reason.isEmpty() && !reasons.contains(reason))
            {
                reasons << reason;
            }
        }
        return reasons;
    }

    /// The number of a count for %Ln (bounded to int)
    static int toCount(qint64 count)
    {
        return int(qBound(qint64(0), count, qint64(std::numeric_limits<int>::max())));
    }

    static QString getPagesText(qint64 pages)
    {
        return pages == 1 ? PDFAppOcrFindPart::tr("1 page") : PDFAppOcrFindPart::tr("%Ln pages", nullptr, toCount(pages));
    }

    static QString getOccurrencesText(qint64 occurrences)
    {
        return occurrences == 1 ? PDFAppOcrFindPart::tr("1 occurrence") : PDFAppOcrFindPart::tr("%Ln occurrences", nullptr, toCount(occurrences));
    }

    /// The text holds white space (linear in the text)
    static bool hasSpace(const QString& text)
    {
        for (const QChar character : text)
        {
            if (character.isSpace())
            {
                return true;
            }
        }
        return false;
    }
};

// -------------------------------------------------------------------------
// PDFAppOcrFindCounter
// -------------------------------------------------------------------------

PDFAppOcrFindCounter::PDFAppOcrFindCounter(PDFAppOcrWorkspace* workspace, QObject* parent) :
    BaseClass(parent),
    m_workspace(workspace)
{
    // The state and its session are outside of the subtree of the part. A count is forgotten only
    // when the words of its page change - a new result, an edit, an undo (the session's pageChanged),
    // never on an analysis or a fingerprint of the state (R11a-14)
    if (PDFOCRDocumentState* state = workspace ? workspace->getState() : nullptr)
    {
        PDFDeferredDeletion::connect(state->getSession(), &PDFOCRSession::pageChanged, this, &PDFAppOcrFindCounter::onStatePageChanged);
        PDFDeferredDeletion::connect(state->getSession(), &PDFOCRSession::pagesChanged, this, &PDFAppOcrFindCounter::onStatePagesChanged);
        PDFDeferredDeletion::connect(state, &PDFOCRDocumentState::pagesChanged, this, &PDFAppOcrFindCounter::onStatePagesChanged);
        PDFDeferredDeletion::connect(state, &PDFOCRDocumentState::revisionChanged, this, &PDFAppOcrFindCounter::onStatePagesChanged);
    }
}

PDFAppOcrFindCounter::~PDFAppOcrFindCounter() = default;

void PDFAppOcrFindCounter::setKey(const QString& text, const PDFOCRSession::FindOptions& options)
{
    if (text == m_text && options.caseSensitive == m_options.caseSensitive && options.wholeWords == m_options.wholeWords)
    {
        return;
    }

    m_text = text;
    m_options = options;
    m_counts.clear();
    cancel();
}

int PDFAppOcrFindCounter::getCount(PDFInteger pageIndex) const
{
    const auto it = m_counts.find(pageIndex);
    return it != m_counts.end() ? it->second : -1;
}

int PDFAppOcrFindCounter::countPage(PDFInteger pageIndex)
{
    const int known = getCount(pageIndex);
    if (known >= 0)
    {
        return known;
    }

    const PDFAppOcrWorkspace* workspace = m_workspace.data();
    const PDFOCRDocumentState* state = workspace ? workspace->getState() : nullptr;
    if (!state)
    {
        return 0;
    }

    // THE ONE MATCHER: the search of the session (whole words, case), its hits of one page
    const int count = PDFAppOcrFindPartHelper::toCount(qint64(state->getSession()->find({ pageIndex }, m_text, m_options).size()));
    m_counts[pageIndex] = count;
    ++m_countedPageCount;
    return count;
}

std::vector<PDFInteger> PDFAppOcrFindCounter::getMissingPages(const std::vector<PDFInteger>& pages) const
{
    std::vector<PDFInteger> missing;
    for (const PDFInteger pageIndex : pages)
    {
        if (getCount(pageIndex) < 0)
        {
            missing.push_back(pageIndex);
        }
    }
    return missing;
}

quint64 PDFAppOcrFindCounter::start(const std::vector<PDFInteger>& pages)
{
    cancel();
    m_requestPages = getMissingPages(pages);
    m_isRunning = true;

    // From the event loop, also without a page to count (the caller waits for finished())
    const quint64 generation = m_generation;
    QMetaObject::invokeMethod(this, &PDFAppOcrFindCounter::onContinue, Qt::QueuedConnection, generation);
    return generation;
}

void PDFAppOcrFindCounter::cancel()
{
    ++m_generation;
    m_isRunning = false;
    m_requestPages.clear();
    m_requestNext = 0;
    m_requestDone = 0;
}

void PDFAppOcrFindCounter::onStatePageChanged(qint64 pageIndex)
{
    // The page is counted again when it is needed
    m_counts.erase(PDFInteger(pageIndex));
}

void PDFAppOcrFindCounter::onStatePagesChanged()
{
    m_counts.clear();
}

void PDFAppOcrFindCounter::onContinue(quint64 generation)
{
    // A retired part takes no queued call (PDFDeferredDeletion removes them); an older request ended
    if (generation != m_generation || !m_isRunning)
    {
        return;
    }

    ++m_turnCount;
    const PDFAppOcrWorkspace* workspace = m_workspace.data();
    const PDFOCRDocumentState* state = workspace && !workspace->isShutDown() ? workspace->getState() : nullptr;

    // One turn: pages until they hold WORDS_PER_TURN words together (at least one page)
    qint64 words = 0;
    while (state && m_requestNext < m_requestPages.size() && words < WORDS_PER_TURN)
    {
        const PDFInteger pageIndex = m_requestPages[m_requestNext++];
        if (getCount(pageIndex) < 0)
        {
            countPage(pageIndex);
            const PDFOCRPageResult* result = state->getSession()->getPage(pageIndex);
            words += result ? qint64(result->getWordCount()) : 0;
        }
        ++m_requestDone;
    }

    if (!state || m_requestNext >= m_requestPages.size())
    {
        m_isRunning = false;
        Q_EMIT finished(generation);
        return;
    }

    QMetaObject::invokeMethod(this, &PDFAppOcrFindCounter::onContinue, Qt::QueuedConnection, generation);
    Q_EMIT progressed(generation);
}

// -------------------------------------------------------------------------
// PDFAppOcrFindScopeBox
// -------------------------------------------------------------------------

PDFAppOcrFindScopeBox::PDFAppOcrFindScopeBox(PDFAppOcrWorkspace* workspace, QWidget* parent) :
    BaseClass(QStringLiteral("ocrFindScope"), LIST_WIDTH, parent),
    m_workspace(workspace)
{
    setToolTip(PDFAppOcrFindPart::getScopeNoteText());
    setAccessibleDescription(PDFAppOcrFindPart::getScopeNoteText());
    updateChoices();
}

PDFAppOcrFindScopeBox::~PDFAppOcrFindScopeBox() = default;

void PDFAppOcrFindScopeBox::updateChoices()
{
    const PDFAppOcrWorkspace* workspace = m_workspace.data();
    const PDFOCRDocumentState* state = workspace && !workspace->isShutDown() ? workspace->getState() : nullptr;
    const PDFOCRReviewCursor* cursor = state ? workspace->getReviewCursor() : nullptr;

    // Frame convert-ocr-find-menus: the second lines are the numbers of now (bounded by the checked
    // pages and the pages with a result; computed when the list opens, not per change)
    QString currentText;
    QString checkedText;
    QString allText;
    if (cursor)
    {
        const PDFInteger currentPage = workspace->getCurrentPage();
        if (currentPage >= 0 && cursor->isReviewPage(currentPage))
        {
            const int words = PDFAppOcrFindPartHelper::toCount(cursor->getPageCounts(currentPage).words);
            currentText = (words == 1 ? PDFAppOcrFindPart::tr("Page %1 · 1 word") : PDFAppOcrFindPart::tr("Page %1 · %Ln words", nullptr, words)).arg(PDFAppLocale::formatNumber(currentPage + 1));
        }
        else if (currentPage >= 0)
        {
            currentText = PDFAppOcrFindPart::tr("Page %1 · no result").arg(PDFAppLocale::formatNumber(currentPage + 1));
        }

        int checkedWithResult = 0;
        for (const PDFInteger pageIndex : state->getCheckedPages())
        {
            checkedWithResult += cursor->isReviewPage(pageIndex) ? 1 : 0;
        }
        checkedText = PDFAppOcrFindPart::tr("%1, %2 with a result").arg(PDFAppOcrFindPartHelper::getPagesText(qint64(state->getCheckedPages().size())), PDFAppLocale::formatNumber(checkedWithResult));

        int withResult = 0;
        for (const PDFInteger pageIndex : state->getResultPages())
        {
            withResult += cursor->isReviewPage(pageIndex) ? 1 : 0;
        }
        allText = withResult == 1 ? PDFAppOcrFindPart::tr("1 page with a result") : PDFAppOcrFindPart::tr("%Ln pages with a result", nullptr, withResult);
    }

    std::vector<PDFAppOcrChoice> choices;
    choices.push_back(PDFAppOcrChoice{ int(PDFAppOcrFindScope::CurrentPage), PDFAppOcrFindPart::getScopeText(PDFAppOcrFindScope::CurrentPage), currentText,
                                       PDFAppOcrFindPart::getScopeIconName(PDFAppOcrFindScope::CurrentPage), QString() });
    choices.push_back(PDFAppOcrChoice{ int(PDFAppOcrFindScope::CheckedPages), PDFAppOcrFindPart::getScopeText(PDFAppOcrFindScope::CheckedPages), checkedText,
                                       PDFAppOcrFindPart::getScopeIconName(PDFAppOcrFindScope::CheckedPages), QString() });
    choices.push_back(PDFAppOcrChoice{ int(PDFAppOcrFindScope::AllResults), PDFAppOcrFindPart::getScopeText(PDFAppOcrFindScope::AllResults), allText,
                                       PDFAppOcrFindPart::getScopeIconName(PDFAppOcrFindScope::AllResults), QString() });
    setChoices(choices);
}

void PDFAppOcrFindScopeBox::showPopup()
{
    updateChoices();
    BaseClass::showPopup();
}

// -------------------------------------------------------------------------
// PDFAppOcrFindPart
// -------------------------------------------------------------------------

PDFAppOcrFindPart::PDFAppOcrFindPart(PDFAppOcrWorkspace* workspace, QWidget* parent) :
    BaseClass(parent),
    PDFRetirable(this),
    m_workspace(workspace)
{
    using Helper = PDFAppOcrFindPartHelper;

    setObjectName(QString::fromLatin1(OBJECT_NAME));

    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(PDFAppToolPanelBuilder::SECTION_GAP);

    // Frame convert-ocr-find: the card
    PDFAppToolCard* card = new PDFAppToolCard(this);
    card->setObjectName(QStringLiteral("ocrFindCard"));
    card->setFieldSpacing();
    layout->addWidget(card);
    QVBoxLayout* body = card->getBodyLayout();

    m_findField = new PDFLineEdit(card);
    m_findField->setObjectName(QStringLiteral("ocrFindText"));
    body->addWidget(Helper::createTextField(tr("Find"), m_findField, card));

    m_replaceField = new PDFLineEdit(card);
    m_replaceField->setObjectName(QStringLiteral("ocrFindReplaceText"));

    // R11a-9: a replacement is at most the text of one word (the bound of PDFOCRValidator)
    m_replaceField->setMaxLength(PDFOCRValidator::MaximumTextLength);
    body->addWidget(Helper::createTextField(tr("Replace"), m_replaceField, card));

    m_scopeBox = new PDFAppOcrFindScopeBox(workspace, card);
    body->addWidget(PDFAppToolCard::createFieldRow(tr("Scope"), m_scopeBox, card));

    QWidget* options = new QWidget(card);
    QHBoxLayout* optionsLayout = new QHBoxLayout(options);
    optionsLayout->setContentsMargins(0, 0, 0, 0);
    optionsLayout->setSpacing(PDFAppToolCard::FIELD_GAP);
    m_caseSensitiveBox = new QCheckBox(tr("Case sensitive"), options);
    m_caseSensitiveBox->setObjectName(QStringLiteral("ocrFindCaseSensitive"));
    optionsLayout->addWidget(m_caseSensitiveBox);
    m_wholeWordsBox = new QCheckBox(tr("Whole words"), options);
    m_wholeWordsBox->setObjectName(QStringLiteral("ocrFindWholeWords"));
    optionsLayout->addWidget(m_wholeWordsBox);
    optionsLayout->addStretch(1);
    body->addWidget(options);

    QWidget* buttons = new QWidget(card);
    QHBoxLayout* buttonsLayout = new QHBoxLayout(buttons);
    buttonsLayout->setContentsMargins(0, 0, 0, 0);
    buttonsLayout->setSpacing(PDFAppToolPanelBuilder::SECTION_GAP);
    m_findNextButton = PDFAppPageWidgets::createButton(tr("Find Next"), QStringLiteral("search"), false, buttons);
    m_findNextButton->setObjectName(QStringLiteral("ocrFindNext"));
    m_findNextButton->setAccessibleName(m_findNextButton->text());
    buttonsLayout->addWidget(m_findNextButton, 1);
    m_replaceAllButton = PDFAppPageWidgets::createButton(tr("Replace All…"), QStringLiteral("replace"), false, buttons);
    m_replaceAllButton->setObjectName(QStringLiteral("ocrFindReplaceAll"));
    m_replaceAllButton->setAccessibleName(m_replaceAllButton->text());
    buttonsLayout->addWidget(m_replaceAllButton, 1);
    body->addWidget(buttons);

    // The info line shows text of the document (the line of the hit): never selectable
    m_infoLabel = Helper::createDocumentTextLabel(QString(), PDFThemeFonts::Role::Small, PDFThemeColors::TextSecondary, card);
    m_infoLabel->setObjectName(QStringLiteral("ocrFindInfo"));
    m_infoLabel->setWordWrap(true);

    // Beside it the button Stop of a running Replace All (hidden otherwise)
    m_infoRow = new QWidget(card);
    QHBoxLayout* infoLayout = new QHBoxLayout(m_infoRow);
    infoLayout->setContentsMargins(0, 0, 0, 0);
    infoLayout->setSpacing(PDFAppToolCard::FIELD_GAP);
    infoLayout->addWidget(m_infoLabel, 1);
    m_stopButton = PDFAppPageWidgets::createButton(tr("Stop"), QStringLiteral("stop"), false, m_infoRow);
    m_stopButton->setObjectName(QStringLiteral("ocrFindStop"));
    m_stopButton->setAccessibleName(tr("Stop Replace All"));
    infoLayout->addWidget(m_stopButton);
    body->addWidget(m_infoRow);

    // The note under the card
    m_noteLabel = new PDFLabel(getNoteText(), PDFThemeFonts::Role::Small, PDFThemeColors::TextSecondary, this);
    m_noteLabel->setObjectName(QStringLiteral("ocrFindNote"));
    m_noteLabel->setWordWrap(true);
    layout->addWidget(m_noteLabel);
    layout->addStretch(1);

    m_counter = new PDFAppOcrFindCounter(workspace, this);
    m_replaceJob = new PDFOCRReplaceJob(workspace && !workspace->isShutDown() ? workspace->getState() : nullptr, this);
    m_replaceTimer = new QTimer(this);
    m_replaceTimer->setInterval(REPLACE_POLL_INTERVAL);

    // The state of the search of the session (a panel built again restores it)
    if (PDFAppOcrFindSessionData* searchData = getSessionData())
    {
        if (searchData->info.kind == PDFAppOcrFindInfo::Kind::Searching)
        {
            // The waiting action belonged to the previous panel
            searchData->info = PDFAppOcrFindInfo();
        }
        if (searchData->isReplacing)
        {
            // The Replace All of the previous panel ended with it: nothing was replaced, and it is said
            searchData->isReplacing = false;
            searchData->info = PDFAppOcrFindInfo();
            searchData->info.kind = PDFAppOcrFindInfo::Kind::ReplaceStopped;
        }
        m_findField->setText(searchData->findText);
        m_replaceField->setText(searchData->replaceText);
        m_caseSensitiveBox->setChecked(searchData->isCaseSensitive);
        m_wholeWordsBox->setChecked(searchData->isWholeWords);
        m_scopeBox->setValue(int(searchData->scope));
        m_counter->setKey(searchData->findText, getOptions());
    }
    else
    {
        m_scopeBox->setValue(int(PDFAppOcrFindScope::CurrentPage));
    }

    // The controls and the counter are children: plain connections. textEdited / clicked /
    // valueChosen are the user's changes only
    connect(m_findField.data(), &QLineEdit::textEdited, this, &PDFAppOcrFindPart::onFindTextEdited);
    connect(m_findField.data(), &QLineEdit::returnPressed, this, &PDFAppOcrFindPart::onFindReturnPressed);
    connect(m_replaceField.data(), &QLineEdit::textEdited, this, &PDFAppOcrFindPart::onReplaceTextEdited);
    connect(m_caseSensitiveBox.data(), &QCheckBox::clicked, this, &PDFAppOcrFindPart::onCaseSensitiveClicked);
    connect(m_wholeWordsBox.data(), &QCheckBox::clicked, this, &PDFAppOcrFindPart::onWholeWordsClicked);
    connect(m_scopeBox.data(), &PDFAppOcrChoiceBox::valueChosen, this, &PDFAppOcrFindPart::onScopeChosen);
    connect(m_findNextButton.data(), &QPushButton::clicked, this, &PDFAppOcrFindPart::onFindNextClicked);
    connect(m_replaceAllButton.data(), &QPushButton::clicked, this, &PDFAppOcrFindPart::onReplaceAllClicked);
    connect(m_counter.data(), &PDFAppOcrFindCounter::finished, this, &PDFAppOcrFindPart::onCounterFinished);
    connect(m_counter.data(), &PDFAppOcrFindCounter::progressed, this, &PDFAppOcrFindPart::onCounterProgressed);
    connect(m_stopButton.data(), &QPushButton::clicked, this, &PDFAppOcrFindPart::onStopClicked);
    connect(m_replaceJob.data(), &PDFOCRReplaceJob::finished, this, &PDFAppOcrFindPart::onReplaceFinished);
    connect(m_replaceTimer.data(), &QTimer::timeout, this, &PDFAppOcrFindPart::onReplaceTimer);

    // A new revision ends the waiting action (the state is outside of the subtree)
    if (PDFOCRDocumentState* state = getState())
    {
        PDFDeferredDeletion::connect(state, &PDFOCRDocumentState::revisionChanged, this, &PDFAppOcrFindPart::onRevisionChanged);
    }

    PDFAppOcrFeatures::apply(this, PDFAppOcrFeature::FindTab);
    updateInfo();
    updateButtons();
}

PDFAppOcrFindPart::~PDFAppOcrFindPart()
{

}

void PDFAppOcrFindPart::registerPart()
{
    PDFAppOcrContributions::addTool(std::make_shared<PDFAppOcrFindContribution>());
}

void PDFAppOcrFindPart::focusFindField()
{
    if (m_findField && !PDFDeferredDeletion::isRetired(this))
    {
        m_findField->setFocus(Qt::ShortcutFocusReason);
        m_findField->selectAll();
    }
}

PDFOCRDocumentState* PDFAppOcrFindPart::getState() const
{
    const PDFAppOcrWorkspace* workspace = m_workspace.data();
    return workspace && !workspace->isShutDown() ? workspace->getState() : nullptr;
}

PDFOCRReviewCursor* PDFAppOcrFindPart::getCursor() const
{
    const PDFAppOcrWorkspace* workspace = m_workspace.data();
    return workspace && !workspace->isShutDown() ? workspace->getReviewCursor() : nullptr;
}

PDFAppOcrFindSessionData* PDFAppOcrFindPart::getSessionData() const
{
    PDFOCRDocumentState* state = getState();
    return state ? &state->getSessionData<PDFAppOcrFindSessionData>() : nullptr;
}

PDFOCRSession::FindOptions PDFAppOcrFindPart::getOptions() const
{
    PDFOCRSession::FindOptions options;
    if (const PDFAppOcrFindSessionData* searchData = getSessionData())
    {
        options.caseSensitive = searchData->isCaseSensitive;
        options.wholeWords = searchData->isWholeWords;
    }
    return options;
}

bool PDFAppOcrFindPart::findNext()
{
    return requestAction(Action::FindNext);
}

bool PDFAppOcrFindPart::replaceAll()
{
    return requestAction(Action::ReplaceAll);
}

bool PDFAppOcrFindPart::isSearching() const
{
    return m_pendingAction != Action::None;
}

std::vector<PDFInteger> PDFAppOcrFindPart::getScopePages(PDFAppOcrFindScope scope) const
{
    std::vector<PDFInteger> pages;
    const PDFOCRDocumentState* state = getState();
    const PDFOCRReviewCursor* cursor = getCursor();
    if (!state || !cursor)
    {
        return pages;
    }

    // The pages of the review of the scope, ascending (bounded by the pages of the document)
    switch (scope)
    {
        case PDFAppOcrFindScope::CurrentPage:
        {
            const PDFInteger currentPage = m_workspace->getCurrentPage();
            if (currentPage >= 0 && cursor->isReviewPage(currentPage))
            {
                pages.push_back(currentPage);
            }
            break;
        }

        case PDFAppOcrFindScope::CheckedPages:
        {
            for (const PDFInteger pageIndex : state->getCheckedPages())
            {
                if (cursor->isReviewPage(pageIndex))
                {
                    pages.push_back(pageIndex);
                }
            }
            break;
        }

        case PDFAppOcrFindScope::AllResults:
        {
            for (const PDFInteger pageIndex : state->getResultPages())
            {
                if (cursor->isReviewPage(pageIndex))
                {
                    pages.push_back(pageIndex);
                }
            }
            break;
        }
    }
    return pages;
}

std::vector<PDFAppOcrFindStop> PDFAppOcrFindPart::getStops(PDFInteger pageIndex) const
{
    std::vector<PDFAppOcrFindStop> stops;
    const PDFOCRDocumentState* state = getState();
    const PDFAppOcrFindSessionData* searchData = getSessionData();
    const PDFOCRPageResult* result = state ? state->getSession()->getPage(pageIndex) : nullptr;
    if (!result || !searchData || searchData->findText.isEmpty())
    {
        return stops;
    }

    const std::vector<PDFOCRSession::FindHit> hits = state->getSession()->find({ pageIndex }, searchData->findText, getOptions());
    if (hits.empty())
    {
        return stops;
    }

    // The places of the words in the reading order (bounded by the words of the page)
    std::map<int, int> wordIndices;
    int index = 0;
    for (const PDFOCRWord* word : result->getWords())
    {
        wordIndices[word->id] = index++;
    }

    // The hits with the same first word are one stop
    std::set<int> firstWords;
    for (const PDFOCRSession::FindHit& hit : hits)
    {
        if (!firstWords.insert(hit.wordId).second)
        {
            continue;
        }

        const auto it = wordIndices.find(hit.wordId);
        PDFAppOcrFindStop stop;
        stop.pageIndex = pageIndex;
        stop.wordId = hit.wordId;
        stop.wordIndex = it != wordIndices.end() ? it->second : -1;
        stop.lineId = hit.lineId;
        stops.push_back(stop);
    }
    std::stable_sort(stops.begin(), stops.end(), &PDFAppOcrFindPartHelper::isStopBefore);
    return stops;
}

bool PDFAppOcrFindPart::requestAction(Action action)
{
    PDFAppOcrFindSessionData* searchData = getSessionData();
    if (!searchData || searchData->findText.isEmpty() || m_isReplacing || PDFDeferredDeletion::isRetired(this))
    {
        return false;
    }

    // A replacement the session would turn into an invalid or a wrong word is refused before the
    // dialog, with the reason (R11a-9)
    if (action == Action::ReplaceAll)
    {
        const QString refusal = getReplacementRefusal(searchData->findText, searchData->replaceText);
        if (!refusal.isEmpty())
        {
            PDFAppOcrFindInfo info;
            info.kind = PDFAppOcrFindInfo::Kind::Refused;
            info.scope = searchData->scope;
            info.text = searchData->findText;
            info.reason = refusal;
            m_counter->cancel();
            m_pendingAction = Action::None;
            setInfo(info);
            announceInfo();
            return true;
        }
    }

    m_counter->setKey(searchData->findText, getOptions());
    const PDFAppOcrFindScope scope = action == Action::ReplaceConfirmed ? m_replaceScope : searchData->scope;
    const std::vector<PDFInteger> pages = getScopePages(scope);
    const std::vector<PDFInteger> missing = m_counter->getMissingPages(pages);

    // One page is counted at once; more pages by the pass from the event loop
    if (missing.size() <= 1)
    {
        for (const PDFInteger pageIndex : missing)
        {
            m_counter->countPage(pageIndex);
        }
        m_counter->cancel();
        m_pendingAction = Action::None;
        runAction(action);
        return true;
    }

    m_pendingAction = action;
    m_pendingGeneration = m_counter->start(pages);

    PDFAppOcrFindInfo info;
    info.kind = PDFAppOcrFindInfo::Kind::Searching;
    info.scope = scope;
    info.text = searchData->findText;
    info.totalPages = qint64(missing.size());
    setInfo(info);
    return true;
}

void PDFAppOcrFindPart::runAction(Action action)
{
    switch (action)
    {
        case Action::None:
            break;
        case Action::FindNext:
            runFindNext();
            break;
        case Action::ReplaceAll:
            runReplaceAll();
            break;
        case Action::ReplaceConfirmed:
            runReplaceConfirmed();
            break;
    }
}

void PDFAppOcrFindPart::runFindNext()
{
    PDFAppOcrFindSessionData* searchData = getSessionData();
    PDFOCRReviewCursor* cursor = getCursor();
    const PDFOCRDocumentState* state = getState();
    if (!searchData || !cursor || !state)
    {
        return;
    }

    // The numbers of the pages of the scope (all known: the pass has run)
    const std::vector<PDFInteger> pages = getScopePages(searchData->scope);
    std::vector<PDFInteger> hitPages;
    qint64 total = 0;
    for (const PDFInteger pageIndex : pages)
    {
        const int count = m_counter->countPage(pageIndex);
        if (count > 0)
        {
            total += count;
            hitPages.push_back(pageIndex);
        }
    }

    PDFAppOcrFindInfo info;
    info.scope = searchData->scope;
    info.text = searchData->findText;
    info.totalPages = qint64(pages.size());
    if (hitPages.empty())
    {
        info.kind = PDFAppOcrFindInfo::Kind::NotFound;
        setInfo(info);
        announceInfo();
        return;
    }

    // Where the search goes from: the current word of the cursor, else before the current page
    PDFInteger fromPage = m_workspace->getCurrentPage();
    int fromIndex = -1;
    const PDFOCRReviewWord current = cursor->getCurrentWord();
    if (current.isValid() && cursor->isReviewPage(current.pageIndex))
    {
        fromPage = current.pageIndex;
        if (const PDFOCRPageResult* result = state->getSession()->getPage(current.pageIndex))
        {
            int index = 0;
            for (const PDFOCRWord* word : result->getWords())
            {
                if (word->id == current.wordId)
                {
                    fromIndex = index;
                    break;
                }
                ++index;
            }
        }
    }

    // The first stop after it in the cyclic order of the scope: at most one round over the pages with
    // a hit (and the first page again)
    const size_t count = hitPages.size();
    const size_t first = size_t(std::lower_bound(hitPages.begin(), hitPages.end(), fromPage) - hitPages.begin());
    PDFAppOcrFindStop found;
    for (size_t k = 0; k <= count && found.wordId == 0; ++k)
    {
        const PDFInteger pageIndex = hitPages[(first + k) % count];
        for (const PDFAppOcrFindStop& stop : getStops(pageIndex))
        {
            if (k > 0 || pageIndex != fromPage || stop.wordIndex > fromIndex)
            {
                found = stop;
                break;
            }
        }
    }

    if (found.wordId == 0)
    {
        info.kind = PDFAppOcrFindInfo::Kind::NotFound;
        setInfo(info);
        announceInfo();
        return;
    }

    // The info line: the number of the word in its line and the start of the line
    info.kind = PDFAppOcrFindInfo::Kind::Found;
    info.pageIndex = found.pageIndex;
    info.pages = qint64(hitPages.size());
    info.occurrences = searchData->scope == PDFAppOcrFindScope::CurrentPage ? qint64(m_counter->getCount(found.pageIndex)) : total;
    const PDFOCRPageResult* result = state->getSession()->getPage(found.pageIndex);
    if (const PDFOCRLine* line = result ? result->findLine(found.lineId) : nullptr)
    {
        int number = 0;
        for (const PDFOCRWord& word : line->words)
        {
            if (word.reviewState == PDFOCRReviewState::Discarded)
            {
                continue;
            }
            ++number;
            if (word.id == found.wordId)
            {
                info.wordNumber = number;
                break;
            }
        }
        info.lineStart = getLineStart(getLineText(*line, nullptr));
    }
    searchData->lastHit = PDFOCRReviewWord{ found.pageIndex, found.wordId };
    setInfo(info);

    // THE HIT IS SHOWN BY THE CURSOR (its first word): the canvas and the tree follow it. Its signal
    // runs foreign code: the part is held by QPointer afterwards
    QPointer<PDFAppOcrFindPart> self(this);
    if (!cursor->setCurrentWord(found.pageIndex, found.wordId) && self)
    {
        if (PDFAppOcrFindSessionData* sessionData = getSessionData())
        {
            sessionData->lastHit = PDFOCRReviewWord();
            info.kind = PDFAppOcrFindInfo::Kind::NotFound;
            setInfo(info);
        }
    }

    if (self)
    {
        announceInfo();
    }
}

void PDFAppOcrFindPart::announceInfo()
{
    const PDFAppOcrFindSessionData* searchData = getSessionData();
    const QString text = searchData ? getInfoText(searchData->info) : QString();
    QPointer<PDFAppOcrFindPart> self(this);
    if (!text.isEmpty())
    {
        Q_EMIT announcementRequested(text);
    }
    if (self)
    {
        Q_EMIT statusChanged();
    }
}

void PDFAppOcrFindPart::runReplaceAll()
{
    PDFAppOcrFindSessionData* searchData = getSessionData();
    PDFOCRDocumentState* state = getState();
    if (!searchData || !state || m_replaceDialog)
    {
        return;
    }

    // The pages of the scope with an occurrence and the ones of them that may be edited now
    const std::vector<PDFInteger> pages = getScopePages(searchData->scope);
    std::vector<PDFInteger> hitPages;
    for (const PDFInteger pageIndex : pages)
    {
        if (m_counter->countPage(pageIndex) > 0)
        {
            hitPages.push_back(pageIndex);
        }
    }

    const PDFOCRReviewEdits edits(state);
    bool hasLongLine = false;
    const std::vector<PDFInteger> editablePages = getReplaceablePages(edits, hitPages, searchData->findText, searchData->replaceText, getOptions(), &hasLongLine);
    std::vector<PDFInteger> leftOutPages;
    std::set_difference(hitPages.begin(), hitPages.end(), editablePages.begin(), editablePages.end(), std::back_inserter(leftOutPages));
    qint64 occurrences = 0;
    for (const PDFInteger pageIndex : editablePages)
    {
        occurrences += m_counter->getCount(pageIndex);
    }

    PDFAppOcrFindInfo info;
    info.scope = searchData->scope;
    info.text = searchData->findText;
    info.totalPages = qint64(pages.size());
    info.leftOutReasons = PDFAppOcrFindPartHelper::getLeftOutReasons(edits, leftOutPages);
    if (hasLongLine && info.leftOutReasons.size() < MAXIMUM_LEFT_OUT)
    {
        info.leftOutReasons << PDFOCRReviewEdits::getLineTooLongText();
    }
    info.leftOutPageCount = qint64(leftOutPages.size());
    if (hitPages.empty())
    {
        info.kind = PDFAppOcrFindInfo::Kind::NotFound;
        setInfo(info);
        announceInfo();
        return;
    }
    if (occurrences == 0)
    {
        // Every page with an occurrence is left out: no dialog, the reasons
        info.kind = PDFAppOcrFindInfo::Kind::NothingReplaced;
        setInfo(info);
        announceInfo();
        return;
    }

    // What the dialog replaces - the key and the pages it lists (it is modal: the fields cannot change
    // while it is open; the answer runs with this key, independent of the fields: R11a-15, R11b-6)
    m_replaceText = searchData->findText;
    m_replaceReplacement = searchData->replaceText;
    m_replaceOptions = getOptions();
    m_replaceScope = searchData->scope;
    m_replacePages = editablePages;
    m_replaceOccurrences = occurrences;
    setInfo(PDFAppOcrFindInfo());
    openReplaceDialog(editablePages, occurrences, info.leftOutReasons, info.leftOutPageCount);
}

void PDFAppOcrFindPart::runReplaceConfirmed()
{
    PDFAppOcrFindSessionData* searchData = getSessionData();
    PDFOCRDocumentState* state = getState();
    if (!searchData || !state)
    {
        return;
    }

    // THE CONFIRMATION COVERS WHAT IS WRITTEN (R11b-6): the pages the dialog listed that may be edited
    // at the answer - a page a recognition delivered while the dialog was open is not replaced; a
    // page that cannot be edited now is left out with its reason
    const PDFOCRReviewEdits edits(state);
    PDFOCRReplaceRequest request;
    request.pages = edits.getEditablePages(m_replacePages);
    request.text = m_replaceText;
    request.replacement = m_replaceReplacement;
    request.options = m_replaceOptions;
    std::vector<PDFInteger> leftOutPages;
    std::set_difference(m_replacePages.begin(), m_replacePages.end(), request.pages.begin(), request.pages.end(), std::back_inserter(leftOutPages));

    // What the end reports beside the numbers of the job
    m_replaceInfo = PDFAppOcrFindInfo();
    m_replaceInfo.scope = m_replaceScope;
    m_replaceInfo.text = m_replaceText;
    m_replaceInfo.totalPages = qint64(m_replacePages.size());
    m_replaceInfo.leftOutReasons = PDFAppOcrFindPartHelper::getLeftOutReasons(edits, leftOutPages);
    m_replaceInfo.leftOutPageCount = qint64(leftOutPages.size());
    m_replacePages.clear();
    if (request.pages.empty())
    {
        m_replaceInfo.kind = PDFAppOcrFindInfo::Kind::NothingReplaced;
        finishReplace(m_replaceInfo);
        return;
    }

    // The records are computed off the thread and taken over as ONE undo step (PDFOCRReplaceJob); the end comes to
    // onReplaceFinished from the event loop
    const PDFOCRPartOutcome outcome = m_replaceJob->start(request);
    if (!outcome.isDone())
    {
        m_replaceInfo.kind = PDFAppOcrFindInfo::Kind::Refused;
        m_replaceInfo.reason = outcome.reason;
        finishReplace(m_replaceInfo);
        return;
    }

    searchData->isReplacing = true;
    m_isReplacing = true;
    m_isReplaceShown = false;
    m_announcedTenths = 0;
    m_replaceTime.start();
    m_replaceTimer->start();

    // The button the user pressed is disabled now and Qt moves the focus on: it comes back at the end, unless the
    // user moved it meanwhile
    const bool hadFocus = m_replaceAllButton && window()->focusWidget() == m_replaceAllButton;
    updateButtons();
    m_replaceFocus = hadFocus ? window()->focusWidget() : nullptr;
}

bool PDFAppOcrFindPart::isReplacing() const
{
    return m_isReplacing;
}

void PDFAppOcrFindPart::onReplaceTimer()
{
    if (!m_isReplacing || !getSessionData() || !m_replaceJob->isRunning())
    {
        // The document is closed: nothing is replaced and there is no report (the end by finished has stopped the
        // timer before)
        m_isReplacing = false;
        m_replaceTimer->stop();
        m_replaceJob->stop();
        updateButtons();
        return;
    }

    if (m_replaceTime.elapsed() < REPLACE_PROGRESS_DELAY)
    {
        return;
    }

    // The page in work: the one after the finished pages
    const qint64 done = m_replaceJob->getDone();
    PDFAppOcrFindInfo info = m_replaceInfo;
    info.kind = PDFAppOcrFindInfo::Kind::Replacing;
    info.totalPages = m_replaceJob->getTotal();
    info.pages = qMin(done + 1, info.totalPages);
    setInfo(info);

    // The start once, then at most every tenth of the pages; never per page
    QString announcement;
    const int tenths = info.totalPages > 0 ? int(done * 10 / info.totalPages) : 0;
    if (!m_isReplaceShown)
    {
        m_isReplaceShown = true;
        m_announcedTenths = tenths;
        announcement = getReplaceStartedText(info.totalPages);
        if (m_replaceFocus && window()->focusWidget() == m_replaceFocus)
        {
            m_stopButton->setFocus(Qt::OtherFocusReason);
            m_replaceFocus = m_stopButton;
        }
    }
    else if (tenths > m_announcedTenths && tenths < 10)
    {
        m_announcedTenths = tenths;
        announcement = getReplaceProgressText(tenths * 10);
    }

    QPointer<PDFAppOcrFindPart> self(this);
    if (!announcement.isEmpty())
    {
        Q_EMIT announcementRequested(announcement);
    }
    if (self)
    {
        Q_EMIT statusChanged();
    }
}

void PDFAppOcrFindPart::onReplaceFinished(const PDFOCRReplaceReport& report)
{
    if (!m_isReplacing)
    {
        return;
    }

    PDFAppOcrFindInfo info = m_replaceInfo;
    switch (report.outcome.status)
    {
        case PDFOCRPartStatus::Done:
        {
            // The pages left out at the end, with the reasons of now; an editable one has a line above the bound
            if (PDFOCRDocumentState* state = getState())
            {
                const PDFOCRReviewEdits edits(state);
                QStringList reasons = PDFAppOcrFindPartHelper::getLeftOutReasons(edits, report.leftOutPages);
                if (!edits.getEditablePages(report.leftOutPages).empty())
                {
                    reasons << PDFOCRReviewEdits::getLineTooLongText();
                }
                for (const QString& reason : std::as_const(reasons))
                {
                    if (info.leftOutReasons.size() < MAXIMUM_LEFT_OUT && !info.leftOutReasons.contains(reason))
                    {
                        info.leftOutReasons << reason;
                    }
                }
            }
            info.leftOutPageCount += qint64(report.leftOutPages.size());
            info.kind = report.occurrences > 0 ? PDFAppOcrFindInfo::Kind::Replaced : PDFAppOcrFindInfo::Kind::NothingReplaced;
            info.occurrences = report.occurrences;
            info.pages = qint64(report.changedPages.size());
            info.isRecounted = report.occurrences > 0 && qint64(report.occurrences) != m_replaceOccurrences;
            break;
        }

        case PDFOCRPartStatus::Canceled:
            info.kind = PDFAppOcrFindInfo::Kind::ReplaceStopped;
            break;

        default:
            info.kind = PDFAppOcrFindInfo::Kind::Refused;
            info.reason = report.outcome.reason;
            break;
    }
    finishReplace(info);
}

void PDFAppOcrFindPart::finishReplace(const PDFAppOcrFindInfo& info)
{
    m_replaceTimer->stop();
    m_isReplacing = false;
    m_replaceOccurrences = 0;
    if (PDFAppOcrFindSessionData* searchData = getSessionData())
    {
        searchData->isReplacing = false;
    }

    // The buttons first: the focus of the button Stop, which goes with the info line, returns to Replace All
    const bool isFocusReturned = m_replaceFocus && window()->focusWidget() == m_replaceFocus;
    m_replaceFocus = nullptr;
    updateButtons();
    if (isFocusReturned && m_replaceAllButton->isEnabled())
    {
        m_replaceAllButton->setFocus(Qt::OtherFocusReason);
    }
    setInfo(info);
    announceInfo();
}

void PDFAppOcrFindPart::onStopClicked()
{
    m_replaceJob->stop();
}

void PDFAppOcrFindPart::retire()
{
    // A closed panel or tool replaces nothing (its report would reach nobody). A panel built again tells it: its part
    // reads isReplacing of the session data
    m_replaceTimer->stop();
    disconnect(m_replaceJob.data(), nullptr, this, nullptr);
    m_replaceJob->stop();
}

std::vector<PDFInteger> PDFAppOcrFindPart::getReplaceablePages(const PDFOCRReviewEdits& edits, const std::vector<PDFInteger>& pages, const QString& text,
                                                               const QString& replacement, const PDFOCRSession::FindOptions& options, bool* hasLongLine) const
{
    // The pages that may be edited now; a phrase (a text with a space) edits its lines as a whole: a
    // page with a hit on a line above the bound of the alignment is left out (SECURITY_TODO item 100,
    // R11a-11) - the line as it is, or the line the replacement makes of it (R11c-2: 250 hits of a
    // phrase of two words replaced by three words make 750 words of 500). Bounded by the hits of the
    // pages and their lines.
    std::vector<PDFInteger> editablePages = edits.getEditablePages(pages);
    const PDFOCRDocumentState* state = getState();
    if (!state || !PDFAppOcrFindPartHelper::hasSpace(text))
    {
        return editablePages;
    }

    std::vector<PDFInteger> result;
    result.reserve(editablePages.size());
    for (const PDFInteger pageIndex : editablePages)
    {
        // The one rule of the bound, asked again by the job of the replacement before each page. The page is searched only
        // when the lengths of its lines leave the bound open: a phrase on 2 000 pages of usual lines searches none
        const PDFOCRPageResult* pageResult = state->getSession()->getPage(pageIndex);
        if (pageResult && (PDFOCRReviewEdits::isAnyReplacementAlignable(*pageResult, text, replacement) ||
                           PDFOCRReviewEdits::isReplacementAlignable(*pageResult, state->getSession()->find({ pageIndex }, text, options), replacement)))
        {
            result.push_back(pageIndex);
        }
        else
        {
            *hasLongLine = true;
        }
    }
    return result;
}

QString PDFAppOcrFindPart::getReplacementRefusal(const QString& text, const QString& replacement)
{
    // A word of the session holds at most PDFOCRValidator::MaximumTextLength valid characters
    const PDFOCRPartOutcome textCheck = PDFOCRReviewEdits::checkLineText(replacement);
    if (!textCheck.isDone())
    {
        return textCheck.reason;
    }

    // A hit inside one word changes the text of the word: a space would make one word of two words
    // (the session splits only the lines of a phrase). A phrase is searched with a space.
    if (PDFAppOcrFindPartHelper::hasSpace(replacement) && !PDFAppOcrFindPartHelper::hasSpace(text))
    {
        return getSpaceInReplacementText();
    }

    if (PDFOCRReviewEdits::getTextWordCount(replacement) > PDFOCRReviewEdits::MaximumAlignedLineWords)
    {
        return PDFOCRReviewEdits::getLineTooLongText();
    }
    return QString();
}

QString PDFAppOcrFindPart::getSpaceInReplacementText()
{
    return tr("A replacement with a space would make one word of two words. Search for a phrase with a space, or correct the line in the tab Review.");
}

PDFAppDocumentChoiceDialog* PDFAppOcrFindPart::openReplaceDialog(const std::vector<PDFInteger>& editablePages, qint64 occurrences, const QStringList& leftOutReasons, qint64 leftOutPageCount)
{
    using Helper = PDFAppOcrFindPartHelper;

    const PDFOCRDocumentState* state = getState();
    if (!state)
    {
        return nullptr;
    }

    // Frame 85: blue, "Cancel" at the leading edge, "Replace All" Primary with its icon
    PDFAppDocumentChoiceDialog* dialog = new PDFAppDocumentChoiceDialog(PDFThemeIcons::Badge::Information,
                                                                        getDialogTitle(occurrences, m_replaceText, m_replaceReplacement, qint64(editablePages.size())),
                                                                        getDialogText(m_replaceReplacement), DIALOG_WIDTH, window());
    dialog->setObjectName(QStringLiteral("ocrFindReplaceAllDialog"));

    // The box of the rows: page + context, at most MAXIMUM_ROWS (bounded: the rows stop the walk)
    QFrame* box = new QFrame(dialog);
    box->setObjectName(QStringLiteral("ocrFindOccurrences"));
    PDFWidgetStyleProperties::set(box, PDFWidgetStyleProperties::NOTE);
    QVBoxLayout* boxLayout = new QVBoxLayout(box);
    boxLayout->setContentsMargins(12, 8, 12, 8);
    boxLayout->setSpacing(2);
    qint64 rows = 0;
    for (const PDFInteger pageIndex : editablePages)
    {
        if (rows >= MAXIMUM_ROWS)
        {
            break;
        }

        const PDFOCRPageResult* result = state->getSession()->getPage(pageIndex);
        for (const PDFOCRSession::FindHit& hit : state->getSession()->find({ pageIndex }, m_replaceText, m_replaceOptions))
        {
            if (rows >= MAXIMUM_ROWS)
            {
                break;
            }

            const PDFOCRLine* line = result ? result->findLine(hit.lineId) : nullptr;
            if (!line)
            {
                continue;
            }

            // A hit inside one word counts from the start of the word, another one from the start of the line
            std::map<int, int> wordOffsets;
            const QString lineText = getLineText(*line, &wordOffsets);
            const int position = hit.singleWord ? wordOffsets[hit.wordId] + hit.position : hit.position;

            QWidget* row = new QWidget(box);
            row->setObjectName(QStringLiteral("ocrFindOccurrence"));
            QHBoxLayout* rowLayout = new QHBoxLayout(row);
            rowLayout->setContentsMargins(0, 0, 0, 0);
            rowLayout->setSpacing(PDFAppToolCard::FIELD_GAP);
            PDFLabel* pageLabel = Helper::createDocumentTextLabel(tr("Page %1").arg(PDFAppLocale::formatNumber(pageIndex + 1)), PDFThemeFonts::Role::SmallMedium, PDFThemeColors::TextPrimary, row);
            pageLabel->setObjectName(QStringLiteral("ocrFindOccurrencePage"));
            pageLabel->setMinimumWidth(56);
            rowLayout->addWidget(pageLabel, 0, Qt::AlignTop);
            PDFLabel* contextLabel = Helper::createDocumentTextLabel(getContext(lineText, position, hit.length), PDFThemeFonts::Role::Small, PDFThemeColors::TextPrimary, row);
            contextLabel->setObjectName(QStringLiteral("ocrFindOccurrenceContext"));
            contextLabel->setWordWrap(true);
            rowLayout->addWidget(contextLabel, 1);
            boxLayout->addWidget(row);
            ++rows;
        }
    }
    if (occurrences > rows)
    {
        PDFLabel* moreLabel = Helper::createDocumentTextLabel(getMoreRowsText(occurrences - rows), PDFThemeFonts::Role::Small, PDFThemeColors::TextSecondary, box);
        moreLabel->setObjectName(QStringLiteral("ocrFindMoreOccurrences"));
        boxLayout->addWidget(moreLabel);
    }
    dialog->addContent(box);

    // The pages with an occurrence that cannot be edited now, with their reasons
    if (leftOutPageCount > 0)
    {
        QWidget* leftOut = new QWidget(dialog);
        leftOut->setObjectName(QStringLiteral("ocrFindLeftOut"));
        QVBoxLayout* leftOutLayout = new QVBoxLayout(leftOut);
        leftOutLayout->setContentsMargins(0, 0, 0, 0);
        leftOutLayout->setSpacing(2);
        for (const QString& reason : leftOutReasons)
        {
            PDFLabel* label = Helper::createDocumentTextLabel(reason, PDFThemeFonts::Role::Small, PDFThemeColors::TextSecondary, leftOut);
            label->setObjectName(QStringLiteral("ocrFindLeftOutReason"));
            label->setWordWrap(true);
            leftOutLayout->addWidget(label);
        }
        PDFLabel* summary = Helper::createDocumentTextLabel(getMoreLeftOutText(leftOutPageCount), PDFThemeFonts::Role::Small, PDFThemeColors::TextSecondary, leftOut);
        summary->setObjectName(QStringLiteral("ocrFindLeftOutCount"));
        summary->setWordWrap(true);
        leftOutLayout->addWidget(summary);
        dialog->addContent(leftOut);
    }

    // Choice Save = "Replace All" (the choices of the dialog are fixed; Cancel and Esc are Cancel)
    dialog->addChoice(tr("Cancel"), PDFAppDocumentChoice::Cancel, false, true, QStringLiteral("ocrFindReplaceCancel"));
    QPushButton* replaceButton = dialog->addChoice(tr("Replace All"), PDFAppDocumentChoice::Save, true, false, QStringLiteral("ocrFindReplaceConfirm"));
    replaceButton->setIcon(PDFThemeIcons::getIcon(QStringLiteral("replace")));

    // Parented to the window, the dialog belongs to the part: its end closes the dialog unanswered
    PDFDeferredDeletion::setOwner(dialog, this);
    m_replaceDialog = dialog;
    PDFAppDocumentChoiceDialog::ask(dialog, this, &PDFAppOcrFindPart::onReplaceAnswered);
    return dialog;
}

void PDFAppOcrFindPart::onReplaceAnswered(PDFAppDocumentChoice choice)
{
    // A retired part gets no answer. The confirmed replacement runs now with the key and the pages of
    // its dialog - no counting pass that a change of a field could cancel (R11a-15): an answer of the
    // user is never dropped silently
    m_replaceDialog = nullptr;
    if (choice == PDFAppDocumentChoice::Save && !PDFDeferredDeletion::isRetired(this))
    {
        runReplaceConfirmed();
    }
    else
    {
        m_replacePages.clear();
        m_replaceOccurrences = 0;
    }
}

void PDFAppOcrFindPart::onFindTextEdited(const QString& text)
{
    if (PDFAppOcrFindSessionData* searchData = getSessionData())
    {
        searchData->findText = text;
    }
    onSearchChanged();
}

void PDFAppOcrFindPart::onReplaceTextEdited(const QString& text)
{
    if (PDFAppOcrFindSessionData* searchData = getSessionData())
    {
        searchData->replaceText = text;
    }
}

void PDFAppOcrFindPart::onCaseSensitiveClicked(bool isChecked)
{
    if (PDFAppOcrFindSessionData* searchData = getSessionData())
    {
        searchData->isCaseSensitive = isChecked;
    }
    onSearchChanged();
}

void PDFAppOcrFindPart::onWholeWordsClicked(bool isChecked)
{
    if (PDFAppOcrFindSessionData* searchData = getSessionData())
    {
        searchData->isWholeWords = isChecked;
    }
    onSearchChanged();
}

void PDFAppOcrFindPart::onScopeChosen(int value)
{
    if (PDFAppOcrFindSessionData* searchData = getSessionData())
    {
        searchData->scope = PDFAppOcrFindPartHelper::getScope(value);
    }
    onSearchChanged();
}

void PDFAppOcrFindPart::onFindNextClicked()
{
    findNext();
}

void PDFAppOcrFindPart::onReplaceAllClicked()
{
    replaceAll();
}

void PDFAppOcrFindPart::onFindReturnPressed()
{
    // Enter in Find finds the next occurrence (the note of frame 83); an empty text finds nothing
    findNext();
}

void PDFAppOcrFindPart::onCounterFinished(quint64 generation)
{
    if (generation != m_pendingGeneration || m_pendingAction == Action::None)
    {
        return;
    }

    // A page changed during the pass (a result arrived, an edit): the pass counts it too
    const PDFAppOcrFindSessionData* searchData = getSessionData();
    if (!searchData)
    {
        m_pendingAction = Action::None;
        return;
    }
    const PDFAppOcrFindScope scope = m_pendingAction == Action::ReplaceConfirmed ? m_replaceScope : searchData->scope;
    const std::vector<PDFInteger> pages = getScopePages(scope);
    if (m_counter->getMissingPages(pages).size() > 1)
    {
        m_pendingGeneration = m_counter->start(pages);
        return;
    }

    const Action action = m_pendingAction;
    m_pendingAction = Action::None;
    runAction(action);
}

void PDFAppOcrFindPart::onCounterProgressed(quint64 generation)
{
    PDFAppOcrFindSessionData* searchData = getSessionData();
    if (generation != m_pendingGeneration || m_pendingAction == Action::None || !searchData)
    {
        return;
    }

    PDFAppOcrFindInfo info = searchData->info;
    info.kind = PDFAppOcrFindInfo::Kind::Searching;
    info.pages = m_counter->getRequestDoneCount();
    info.totalPages = m_counter->getRequestPageCount();
    setInfo(info);
}

void PDFAppOcrFindPart::onRevisionChanged()
{
    if (m_pendingAction == Action::None)
    {
        return;
    }

    // A new revision ends the waiting action
    m_counter->cancel();
    m_pendingAction = Action::None;
    setInfo(PDFAppOcrFindInfo());
    Q_EMIT statusChanged();
}

void PDFAppOcrFindPart::onSearchChanged()
{
    // Another text, options or scope: the waiting action ends, the info line is empty. A running Replace All has the
    // key of its dialog and goes on; the line is its own until it ends
    if (const PDFAppOcrFindSessionData* searchData = getSessionData())
    {
        m_counter->setKey(searchData->findText, getOptions());
    }
    m_counter->cancel();
    m_pendingAction = Action::None;
    if (!m_isReplacing)
    {
        setInfo(PDFAppOcrFindInfo());
    }
    updateButtons();
    Q_EMIT statusChanged();
}

void PDFAppOcrFindPart::setInfo(const PDFAppOcrFindInfo& info)
{
    if (PDFAppOcrFindSessionData* searchData = getSessionData())
    {
        searchData->info = info;
    }
    updateInfo();
}

void PDFAppOcrFindPart::updateInfo()
{
    const PDFAppOcrFindSessionData* searchData = getSessionData();
    const QString text = searchData ? getInfoText(searchData->info) : QString();
    if (m_infoLabel)
    {
        m_infoLabel->setText(text);
        PDFAppOcrFeatures::apply(m_infoLabel, PDFAppOcrFeature::FindTab, !text.isEmpty());
    }
    if (m_infoRow && m_stopButton)
    {
        const bool isReplaceShown = searchData && searchData->info.kind == PDFAppOcrFindInfo::Kind::Replacing;
        PDFAppOcrFeatures::apply(m_stopButton, PDFAppOcrFeature::FindTab, isReplaceShown);
        PDFAppOcrFeatures::apply(m_infoRow, PDFAppOcrFeature::FindTab, !text.isEmpty());
    }
}

void PDFAppOcrFindPart::updateButtons()
{
    const PDFAppOcrFindSessionData* searchData = getSessionData();
    const bool isEmpty = !searchData || searchData->findText.isEmpty();
    const QString reason = m_isReplacing ? getReplacingReason() : (isEmpty ? getEmptyTextReason() : QString());
    for (QPushButton* button : { m_findNextButton.data(), m_replaceAllButton.data() })
    {
        if (button)
        {
            // A disabled button says why
            button->setEnabled(searchData && !isEmpty && !m_isReplacing);
            button->setToolTip(reason);
            button->setAccessibleDescription(reason);
        }
    }
}

QString PDFAppOcrFindPart::getStatusText() const
{
    const PDFAppOcrFindSessionData* searchData = getSessionData();
    return searchData ? getStatusText(searchData->info) : QString();
}

QString PDFAppOcrFindPart::getScopeText(PDFAppOcrFindScope scope)
{
    switch (scope)
    {
        case PDFAppOcrFindScope::CurrentPage:
            return tr("Current page");
        case PDFAppOcrFindScope::CheckedPages:
            return tr("Checked pages");
        case PDFAppOcrFindScope::AllResults:
            return tr("All results");
    }
    return QString();
}

QString PDFAppOcrFindPart::getScopeIconName(PDFAppOcrFindScope scope)
{
    switch (scope)
    {
        case PDFAppOcrFindScope::CurrentPage:
            return QStringLiteral("page-current");
        case PDFAppOcrFindScope::CheckedPages:
            return QStringLiteral("check-circle");
        case PDFAppOcrFindScope::AllResults:
            return QStringLiteral("list");
    }
    return QString();
}

QString PDFAppOcrFindPart::getScopeNoteText()
{
    return tr("Scope: where Find Next and Replace All look.");
}

QString PDFAppOcrFindPart::getNoteText()
{
    return tr("Replacement changes only the invisible text, not the scanned image. Replace All shows the occurrences first and is a single undo step. Enter in Find finds the next occurrence.");
}

QString PDFAppOcrFindPart::getEmptyTextReason()
{
    return tr("Type the text to find.");
}

QString PDFAppOcrFindPart::getReplacingReason()
{
    return tr("Replace All is running. Wait until it ends or stop it.");
}

QString PDFAppOcrFindPart::getReplaceStartedText(qint64 pages)
{
    return tr("Replace All has started on %1.").arg(PDFAppOcrFindPartHelper::getPagesText(pages));
}

QString PDFAppOcrFindPart::getReplaceProgressText(int percent)
{
    return tr("Replace All: %1 % done.").arg(PDFAppLocale::formatNumber(percent));
}

QString PDFAppOcrFindPart::getInfoText(const PDFAppOcrFindInfo& info)
{
    using Kind = PDFAppOcrFindInfo::Kind;
    using Helper = PDFAppOcrFindPartHelper;

    switch (info.kind)
    {
        case Kind::None:
            break;

        case Kind::Searching:
            return tr("Searching… %1 of %2").arg(PDFAppLocale::formatNumber(info.pages), Helper::getPagesText(info.totalPages));

        case Kind::Found:
        {
            // Frame 83: "Found on page 3, word 7 of the line “This chapter summarizes…”. 2 occurrences on this page."
            const QString found = tr("Found on page %1, word %2 of the line “%3”.").arg(PDFAppLocale::formatNumber(info.pageIndex + 1), PDFAppLocale::formatNumber(info.wordNumber), info.lineStart);
            const QString occurrences = info.scope == PDFAppOcrFindScope::CurrentPage ? tr("%1 on this page.").arg(Helper::getOccurrencesText(info.occurrences))
                                                                                      : tr("%1 on %2.").arg(Helper::getOccurrencesText(info.occurrences), Helper::getPagesText(info.pages));
            return found + QChar(' ') + occurrences;
        }

        case Kind::NotFound:
        {
            if (info.totalPages == 0)
            {
                switch (info.scope)
                {
                    case PDFAppOcrFindScope::CurrentPage:
                        return tr("The current page has no recognized text to search.");
                    case PDFAppOcrFindScope::CheckedPages:
                        return tr("No checked page has recognized text to search.");
                    case PDFAppOcrFindScope::AllResults:
                        return tr("No page has recognized text to search.");
                }
            }

            switch (info.scope)
            {
                case PDFAppOcrFindScope::CurrentPage:
                    return tr("“%1” was not found on the current page.").arg(info.text);
                case PDFAppOcrFindScope::CheckedPages:
                    return tr("“%1” was not found on the checked pages.").arg(info.text);
                case PDFAppOcrFindScope::AllResults:
                    return tr("“%1” was not found in the recognized text.").arg(info.text);
            }
            break;
        }

        case Kind::Replaced:
        case Kind::NothingReplaced:
        {
            QStringList texts;
            if (info.kind == Kind::Replaced)
            {
                texts << tr("%1 replaced on %2.").arg(Helper::getOccurrencesText(info.occurrences), Helper::getPagesText(info.pages));
                if (info.isRecounted)
                {
                    texts << getRecountedText();
                }
            }
            else
            {
                texts << tr("Nothing was replaced.");
            }
            texts << info.leftOutReasons;
            if (info.leftOutPageCount > 0)
            {
                texts << getMoreLeftOutText(info.leftOutPageCount);
            }
            return texts.join(QChar(' '));
        }

        case Kind::Refused:
            return tr("Nothing was replaced.") + QChar(' ') + info.reason;

        case Kind::Replacing:
            return tr("Replacing on page %1 of %2").arg(PDFAppLocale::formatNumber(info.pages), PDFAppLocale::formatNumber(info.totalPages));

        case Kind::ReplaceStopped:
            return tr("Replace All was stopped. Nothing was replaced.");
    }

    return QString();
}

QString PDFAppOcrFindPart::getStatusText(const PDFAppOcrFindInfo& info)
{
    switch (info.kind)
    {
        case PDFAppOcrFindInfo::Kind::Found:
            // Frame 83: "Ctrl+F · Found “deve1oped” on page 3" (the shortcut hint is the status bar's)
            return tr("Found “%1” on page %2").arg(info.text, PDFAppLocale::formatNumber(info.pageIndex + 1));
        case PDFAppOcrFindInfo::Kind::NotFound:
            return tr("“%1” was not found").arg(info.text);
        case PDFAppOcrFindInfo::Kind::Replaced:
            return tr("%1 replaced").arg(PDFAppOcrFindPartHelper::getOccurrencesText(info.occurrences));
        case PDFAppOcrFindInfo::Kind::NothingReplaced:
        case PDFAppOcrFindInfo::Kind::Refused:
        case PDFAppOcrFindInfo::Kind::ReplaceStopped:
            return tr("Nothing was replaced");
        case PDFAppOcrFindInfo::Kind::Replacing:
            return getInfoText(info);
        default:
            break;
    }
    return QString();
}

QString PDFAppOcrFindPart::getDialogTitle(qint64 occurrences, const QString& text, const QString& replacement, qint64 pages)
{
    // Frame 85: "Replace 7 occurrences of “deve1oped” with “developed” on 5 pages?"
    using Helper = PDFAppOcrFindPartHelper;
    if (replacement.isEmpty())
    {
        // R11a-13, R11b-16: an empty replacement removes the occurrences
        return tr("Remove %1 of “%2” on %3?").arg(Helper::getOccurrencesText(occurrences), text, Helper::getPagesText(pages));
    }
    return tr("Replace %1 of “%2” with “%3” on %4?").arg(Helper::getOccurrencesText(occurrences), text, replacement, Helper::getPagesText(pages));
}

QString PDFAppOcrFindPart::getDialogText()
{
    return tr("The replacement changes only the invisible text, not the scanned image. The whole replacement can be undone in a single step.");
}

QString PDFAppOcrFindPart::getDialogText(const QString& replacement)
{
    if (replacement.isEmpty())
    {
        return getDialogText() + QChar(' ') + getEmptyReplacementText();
    }
    return getDialogText();
}

QString PDFAppOcrFindPart::getEmptyReplacementText()
{
    return tr("Words that become empty are marked as not text.");
}

QString PDFAppOcrFindPart::getRecountedText()
{
    // True in both cases (R14b-2): an edit while the question was open, and one while the replacement ran
    return tr("Some pages changed meanwhile: the occurrences were counted again.");
}

QString PDFAppOcrFindPart::getMoreRowsText(qint64 count)
{
    return count == 1 ? tr("… and 1 more occurrence") : tr("… and %Ln more occurrences", nullptr, PDFAppOcrFindPartHelper::toCount(count));
}

QString PDFAppOcrFindPart::getMoreLeftOutText(qint64 count)
{
    return count == 1 ? tr("1 page with an occurrence is left out.") : tr("%Ln pages with an occurrence are left out.", nullptr, PDFAppOcrFindPartHelper::toCount(count));
}

QString PDFAppOcrFindPart::getLineStart(const QString& lineText)
{
    if (lineText.size() <= LINE_START_LENGTH)
    {
        return lineText;
    }

    // After the last whole word that fits (a space at most at LINE_START_LENGTH)
    const qsizetype space = lineText.lastIndexOf(QChar(' '), LINE_START_LENGTH);
    const QString start = space > 0 ? lineText.left(space) : lineText.left(LINE_START_LENGTH);
    return start + QChar(0x2026);
}

QString PDFAppOcrFindPart::getContext(const QString& lineText, int position, int length)
{
    const int size = int(qMin<qsizetype>(lineText.size(), std::numeric_limits<int>::max()));
    position = qBound(0, position, size);
    length = qBound(0, length, size - position);
    const int hitEnd = position + length;

    // Before the hit: from the first whole word in the window
    int start = position - CONTEXT_BEFORE;
    if (start <= 0)
    {
        start = 0;
    }
    else if (lineText.at(start - 1) != QChar(' '))
    {
        const qsizetype space = lineText.indexOf(QChar(' '), start);
        start = (space < 0 || space >= position) ? position : int(space) + 1;
    }

    // After the hit: to the last whole word in the window
    int end = hitEnd + CONTEXT_AFTER;
    if (end >= size)
    {
        end = size;
    }
    else if (lineText.at(end) != QChar(' '))
    {
        const qsizetype space = lineText.lastIndexOf(QChar(' '), end);
        end = space < hitEnd ? hitEnd : int(space);
    }

    QString context = lineText.mid(start, end - start).trimmed();
    bool isCutAtEnd = end < size;
    if (context.size() > MAXIMUM_CONTEXT)
    {
        context.truncate(MAXIMUM_CONTEXT);
        isCutAtEnd = true;
    }

    if (start > 0)
    {
        context.prepend(QChar(0x2026));
    }
    if (isCutAtEnd)
    {
        context.append(QChar(0x2026));
    }
    return context;
}

QString PDFAppOcrFindPart::getLineText(const PDFOCRLine& line, std::map<int, int>* wordOffsets)
{
    // As the search of the session joins the line (PDFOCRLine::getText): Not text is skipped
    QString text;
    bool isFirst = true;
    for (const PDFOCRWord& word : line.words)
    {
        if (word.reviewState == PDFOCRReviewState::Discarded)
        {
            continue;
        }

        if (!isFirst)
        {
            text += QChar(' ');
        }
        isFirst = false;

        if (wordOffsets)
        {
            (*wordOffsets)[word.id] = int(qMin<qsizetype>(text.size(), std::numeric_limits<int>::max()));
        }
        text += word.text;
    }
    return text;
}

// -------------------------------------------------------------------------
// PDFAppOcrFindContribution
// -------------------------------------------------------------------------

void PDFAppOcrFindContribution::attach(const PDFAppOcrToolParts& parts) const
{
    createPart(parts);
}

void PDFAppOcrFindContribution::attachPanel(const PDFAppOcrToolParts& parts) const
{
    createPart(parts);
}

PDFAppOcrFindPart* PDFAppOcrFindContribution::createPart(const PDFAppOcrToolParts& parts)
{
    if (!parts.findPage || !parts.workspace)
    {
        return nullptr;
    }

    if (PDFAppOcrFindPart* part = getPart(parts.findPage))
    {
        return part;
    }

    // A part: a child of the page of the tab, closed with the panel
    PDFAppOcrFindPart* part = new PDFAppOcrFindPart(parts.workspace, parts.findPage);
    if (QBoxLayout* layout = qobject_cast<QBoxLayout*>(parts.findPage->layout()))
    {
        layout->addWidget(part);
    }
    return part;
}

PDFAppOcrFindPart* PDFAppOcrFindContribution::getPart(QWidget* findPage)
{
    return findPage ? findPage->findChild<PDFAppOcrFindPart*>(QString::fromLatin1(PDFAppOcrFindPart::OBJECT_NAME), Qt::FindDirectChildrenOnly) : nullptr;
}

}   // namespace pdf

#include "moc_pdfappocrfind.cpp"
