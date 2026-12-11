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

#include "pdfappeditcontentfind.h"

#include "pdfappcommand.h"
#include "pdfappdocumentsearchindex.h"
#include "pdfappeditcontentcontext.h"
#include "pdfappeditcontentregistry.h"
#include "pdfappeditcontentscene.h"
#include "pdfappeditcontentselection.h"
#include "pdfappeditcontenttextedit.h"
#include "pdfappeditcontentview.h"
#include "pdfapplocale.h"
#include "pdfapppagelayout.h"

#include "pdfcomponentbuttons.h"
#include "pdfcontentcommands_text.h"
#include "pdfcontenteditsession.h"
#include "pdfcontenttext.h"
#include "pdfdocumenttextindex.h"
#include "pdfexception.h"
#include "pdffluentwidgets.h"
#include "pdfpainterutils.h"
#include "pdfthemecolors.h"
#include "pdfthememanager.h"
#include "pdfthemeiconengine.h"
#include "pdfwidgetstyleproperties.h"

#include <QApplication>
#include <QGraphicsItem>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLineEdit>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSignalBlocker>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrentRun>

#include <algorithm>
#include <set>
#include <utility>

namespace pdf
{

// ---------------------------------------------------------------- helpers

/// What the entries and the controller share
class PDFAppEditContentFindHelper
{
public:
    PDFAppEditContentFindHelper() = delete;

    /// The node or an ancestor of it is hidden in the editor (the walk up is bounded by the depth of the tree)
    static bool isHidden(const PDFContentEditSession* session, const PDFContentContainer& container, PDFContentNodeId nodeId)
    {
        PDFContentNodeId current = nodeId;
        for (int level = 0; level < PDFContentContainer::MAXIMUM_DEPTH + 2 && current.isValid(); ++level)
        {
            if (session->isNodeHidden(PDFContentNodeReference{ container.getKey(), current }))
            {
                return true;
            }
            const PDFContentNodePointer parent = container.getParent(current);
            current = parent ? parent->getId() : PDFContentNodeId();
        }
        return false;
    }

    /// The text may be changed by Replace (R7-4): on the edited container the rule of the context
    /// (PDFAppEditContentContext::isNodeChangeable); on another page (Replace All of All pages) the same rule for its
    /// root: the container is loaded and not read-only, the node exists, and neither it nor an ancestor is locked (the
    /// walk up is bounded by the depth of the tree)
    static bool isChangeable(const PDFAppEditContentContext* context, const PDFContentNodeReference& node)
    {
        if (node.container == context->getContainerKey())
        {
            return context->isNodeChangeable(node);
        }

        const PDFContentContainerPointer container = context->getSession()->getContainer(node.container);
        if (!container || container->isReadOnly() || !container->getNode(node.node))
        {
            return false;
        }
        PDFContentNodeId current = node.node;
        for (int level = 0; level < PDFContentContainer::MAXIMUM_DEPTH + 2 && current.isValid(); ++level)
        {
            if (context->getSession()->isNodeLocked(PDFContentNodeReference{ node.container, current }))
            {
                return false;
            }
            const PDFContentNodePointer parent = container->getParent(current);
            current = parent ? parent->getId() : PDFContentNodeId();
        }
        return true;
    }

    /// The matrix from the default space of the container of the matches to the page (identity when unknown)
    static QTransform getToPage(const PDFAppEditContentContext* context, const PDFContentContainerKey& key)
    {
        const std::optional<QTransform> matrix = PDFAppEditContentGeometryHelper::getContainerToPageMatrix(*context->getSession(), key, context->getIsolationPath());
        return matrix ? *matrix : QTransform();
    }

    static QString formatNumber(qint64 value) { return PDFAppLocale::formatNumber(value); }

    /// A count of a text, the singular right in English also without a translation (as the search of Redact)
    static QString plural(int count, const char* singular, const char* pluralText)
    {
        return QCoreApplication::translate("pdf::PDFAppEditContentFindController", count == 1 ? singular : pluralText, nullptr, count);
    }

    /// The result of a replacement: the replaced matches and the kept ones
    static QString getReplacedText(int replaced, int skipped)
    {
        QString text = plural(replaced, QT_TR_NOOP("%Ln match replaced."), QT_TR_NOOP("%Ln matches replaced."));
        if (skipped > 0)
        {
            text += QLatin1Char(' ') + plural(skipped, QT_TR_NOOP("%Ln match in locked or uneditable text kept."), QT_TR_NOOP("%Ln matches in locked or uneditable text kept."));
        }
        return text;
    }

    /// The first character of the replacement, which goes to a fallback font / has no font, at the matches of one container
    /// (the matches inside of forms are kept, not classified; a text object is classified once; the walk stops when both
    /// kinds are known): the font at the match names the notice, as the typing does
    static void classifyReplacement(PDFContentEditSession* session, const PDFContentContainerKey& key, const QString& replacement, const std::vector<PDFContentTextSearchMatch>& matches,
                                    std::optional<char32_t>* fallback, QString* fallbackFont, std::optional<char32_t>* withoutFont, QString* missingFont)
    {
        const QList<uint> codePoints = replacement.toUcs4();
        std::set<PDFContentNodeId> classified;
        for (const PDFContentTextSearchMatch& match : matches)
        {
            if (*fallback && *withoutFont)
            {
                return;
            }
            if (match.isInForm() || match.parts.empty() || !classified.insert(match.parts.front().textObject).second)
            {
                continue;
            }

            const PDFContentNodeReference text{ key, match.parts.front().textObject };
            const PDFContentTextModel model = PDFContentTextCommands::getModel(session, text);
            const size_t position = match.parts.front().firstItem;
            const std::vector<PDFContentTextEncoding> encodings = PDFContentTextCommands::classifyText(session, text, position, replacement);
            const PDFContentTextRangeState state = model.getRangeState(position, 1);
            const QString fontName = state.fontName && !state.fontName->isEmpty() ? *state.fontName : PDFAppEditContentFindController::tr("the font");
            for (size_t i = 0; i < encodings.size() && i < size_t(codePoints.size()); ++i)
            {
                if (encodings[i] == PDFContentTextEncoding::WithoutFont && !*withoutFont)
                {
                    *withoutFont = char32_t(codePoints[qsizetype(i)]);
                    *missingFont = fontName;
                }
                else if (encodings[i] == PDFContentTextEncoding::Fallback && !*fallback)
                {
                    *fallback = char32_t(codePoints[qsizetype(i)]);
                    *fallbackFont = fontName;
                }
            }
        }
    }
};

/// The highlights of the matches on the canvas (frame -text-find-replace: match, match-current): a permanent overlay
/// of the layer Markers, which accepts no events and paints the matches of the controller while the panel is shown
class PDFAppEditContentFindHighlightItem : public QGraphicsItem
{
public:
    explicit PDFAppEditContentFindHighlightItem(PDFAppEditContentContext* context) : m_context(context)
    {
        setAcceptedMouseButtons(Qt::NoButton);
        setAcceptHoverEvents(false);
        setFlag(QGraphicsItem::ItemIsFocusable, false);
    }

    virtual ~PDFAppEditContentFindHighlightItem() override;

    virtual QRectF boundingRect() const override { return m_boundingRect; }

    virtual void paint(QPainter* painter, const QStyleOptionGraphicsItem* option, QWidget* widget) override
    {
        Q_UNUSED(option);
        Q_UNUSED(widget);
        if (m_matches.empty())
        {
            return;
        }

        PDFPainterStateGuard guard(painter);
        painter->setCompositionMode(QPainter::CompositionMode_Multiply);
        painter->setPen(Qt::NoPen);
        const QColor matchColor = PDFThemeManager::getInstance()->getColor(PDFThemeColors::SearchMatch);
        const QColor currentColor = PDFThemeManager::getInstance()->getColor(PDFThemeColors::SearchMatchCurrent);
        for (size_t i = 0; i < m_matches.size(); ++i)
        {
            if (int(i) != m_currentIndex)
            {
                painter->fillPath(m_matches[i], matchColor);
            }
        }
        if (m_currentIndex >= 0 && size_t(m_currentIndex) < m_matches.size())
        {
            QPen pen(PDFThemeManager::getInstance()->getColor(PDFThemeColors::SearchMatchBorder));
            pen.setCosmetic(true);
            pen.setWidthF(1.0);
            painter->setPen(pen);
            painter->setBrush(currentColor);
            painter->drawPath(m_matches[size_t(m_currentIndex)]);
        }
    }

    /// Reads the matches of the controller again (the link calls it at every change)
    void refresh()
    {
        std::vector<QPainterPath> matches;
        int currentIndex = -1;
        QRectF boundingRect;
        PDFAppEditContentFindController* controller = PDFAppEditContentFind::getController(m_context.data());
        if (controller && controller->isPanelVisible() && m_context && controller->getMatchesContainer() == m_context->getContainerKey())
        {
            // One path per match (its glyph quads united, so an overlap is not darker), in the default space of the page
            const QTransform toPage = PDFAppEditContentFindHelper::getToPage(m_context.data(), controller->getMatchesContainer());
            for (const PDFContentTextSearchMatch& match : controller->getMatches())
            {
                QPainterPath path;
                path.setFillRule(Qt::WindingFill);
                for (const PDFContentTextSearchPart& part : match.parts)
                {
                    for (const QPolygonF& quad : part.quads)
                    {
                        path.addPolygon(toPage.map(quad));
                        path.closeSubpath();
                    }
                }
                boundingRect |= path.boundingRect();
                matches.push_back(path);
            }
            currentIndex = controller->getCurrentIndex();
        }

        prepareGeometryChange();
        m_matches = std::move(matches);
        m_currentIndex = currentIndex;
        m_boundingRect = boundingRect.adjusted(-1.0, -1.0, 1.0, 1.0);
        update();
    }

    /// The link, which refreshes the item (a child of the scene); the item forgets it in its destructor
    QPointer<QObject> m_link;

private:
    QPointer<PDFAppEditContentContext> m_context;
    std::vector<QPainterPath> m_matches;
    int m_currentIndex = -1;
    QRectF m_boundingRect;
};

/// The link of the highlights to the controller: a QObject child of the scene, which forwards the signal changed of
/// the controller to the item (the item is no QObject, zadani_gui.md 4.14). The scene deletes its items before its
/// children: the item clears the pointer in its destructor.
class PDFAppEditContentFindHighlightLink : public QObject
{
public:
    explicit PDFAppEditContentFindHighlightLink(PDFAppEditContentFindHighlightItem* item, PDFAppEditContentContext* context, QObject* parent) :
        QObject(parent),
        m_item(item),
        m_context(context)
    {
        // The controller is a foreign sender (a child of the context); the context too (a new session, a page)
        if (PDFAppEditContentFindController* controller = PDFAppEditContentFind::getController(context))
        {
            PDFDeferredDeletion::connect(controller, &PDFAppEditContentFindController::changed, this, &PDFAppEditContentFindHighlightLink::onChanged);
        }
        if (context)
        {
            PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::containerChanged, this, &PDFAppEditContentFindHighlightLink::onChanged);
        }
    }

    void forgetItem() { m_item = nullptr; }

private:
    void onChanged()
    {
        if (m_item)
        {
            m_item->refresh();
        }
    }

    PDFAppEditContentFindHighlightItem* m_item = nullptr;
    QPointer<PDFAppEditContentContext> m_context;
};

PDFAppEditContentFindHighlightItem::~PDFAppEditContentFindHighlightItem()
{
    if (PDFAppEditContentFindHighlightLink* link = static_cast<PDFAppEditContentFindHighlightLink*>(m_link.data()))
    {
        link->forgetItem();
    }
}

// ---------------------------------------------------------------- the entries of this file (registerParts)

/// The controller (PDFAppEditContentServiceIds::FIND)
class PDFAppEditContentFindServiceEntry : public PDFAppEditContentServiceEntry
{
public:
    virtual QString getId() const override { return QString::fromLatin1(PDFAppEditContentServiceIds::FIND); }

    virtual QObject* createService(PDFAppEditContentContext* context, QObject* parent) const override
    {
        return new PDFAppEditContentFindController(context, parent);
    }
};

/// Find of the toolbar and search.find of the application (Ctrl+F): shows or hides the panel
class PDFAppEditContentFindActionEntry : public PDFAppEditContentDescribedActionEntry
{
public:
    using D = PDFAppEditContentActionDescriptor;

    // The text is of PDFAppEditContentFindPanel (its tr): QT_TRANSLATE_NOOP with that context
    PDFAppEditContentFindActionEntry() :
        PDFAppEditContentDescribedActionEntry({ .id = PDFAppEditContentActionIds::FIND, .translate = &PDFAppEditContentFindPanel::tr,
                                                .title = QT_TRANSLATE_NOOP("pdf::PDFAppEditContentFindPanel", "Find"), .iconName = "find-replace",
                                                .placements = { D::placement(PDFAppEditContentMenuIds::TOOLBAR,
                                                                             PDFAppEditContentMenuIds::GROUP_TOOLBAR_MODES, 200) },
                                                .applicationCommandIds = { PDFAppCommands::find() }, .isCheckable = true })
    {
    }

    /// The search reads the page: also in Preview and on a read-only page, not during a run
    virtual bool isEnabled(const PDFAppEditContentContext* context) const override
    {
        return context && !context->isRunning() && context->getPageIndex() >= 0 && PDFAppEditContentFind::getController(context);
    }

    virtual bool isChecked(const PDFAppEditContentContext* context) const override
    {
        const PDFAppEditContentFindController* controller = PDFAppEditContentFind::getController(context);
        return controller && controller->isPanelVisible();
    }

    virtual void trigger(PDFAppEditContentContext* context) const override
    {
        if (PDFAppEditContentFindController* controller = PDFAppEditContentFind::getController(context))
        {
            if (controller->isPanelVisible())
            {
                controller->setPanelVisible(false);
            }
            else
            {
                controller->showAndFocus();
            }
        }
    }
};

/// The panel over the canvas
class PDFAppEditContentFindPanelEntry : public PDFAppEditContentCanvasWidgetEntry
{
public:
    virtual QString getId() const override { return QStringLiteral("find-replace"); }
    virtual Place getPlace() const override { return Place::FloatingPanel; }

    virtual QWidget* createWidget(PDFAppEditContentContext* context, PDFAppEditContentCanvas* canvas) const override
    {
        return new PDFAppEditContentFindPanel(context, canvas);
    }
};

/// The highlights of the matches
class PDFAppEditContentFindOverlayEntry : public PDFAppEditContentOverlayEntry
{
public:
    virtual QString getId() const override { return QStringLiteral("find-matches"); }
    virtual PDFAppEditContentSceneLayer getLayer() const override { return PDFAppEditContentSceneLayer::Markers; }

    virtual QGraphicsItem* createOverlay(PDFAppEditContentContext* context, PDFAppEditContentScene* scene) const override
    {
        PDFAppEditContentFindHighlightItem* item = new PDFAppEditContentFindHighlightItem(context);
        item->m_link = new PDFAppEditContentFindHighlightLink(item, context, scene);
        item->refresh();
        return item;
    }
};

// ---------------------------------------------------------------- PDFAppEditContentFind

void PDFAppEditContentFind::registerParts(PDFAppEditContentRegistry* registry)
{
    registry->addService(std::make_unique<PDFAppEditContentFindServiceEntry>());
    registry->addAction(std::make_unique<PDFAppEditContentFindActionEntry>());
    registry->addCanvasWidget(std::make_unique<PDFAppEditContentFindPanelEntry>());
    registry->addOverlay(std::make_unique<PDFAppEditContentFindOverlayEntry>());
}

PDFAppEditContentFindController* PDFAppEditContentFind::getController(const PDFAppEditContentContext* context)
{
    return context ? qobject_cast<PDFAppEditContentFindController*>(context->getService(QString::fromLatin1(PDFAppEditContentServiceIds::FIND))) : nullptr;
}

PDFAppEditContentFindCountPointer PDFAppEditContentFind::count(PDFDocumentPointer document,
                                                               std::shared_ptr<const PDFDocumentTextIndex> index,
                                                               QString query,
                                                               PDFContentTextSearchOptions options,
                                                               std::shared_ptr<PDFAppCancelFlag> cancelFlag)
{
    // A worker: plain values and shared pointers only
    std::shared_ptr<PDFAppEditContentFindCount> result = std::make_shared<PDFAppEditContentFindCount>();
    if (!document)
    {
        result->isCanceled = true;
        return result;
    }

    try
    {
        if (!index)
        {
            index = PDFDocumentTextIndex::build(document.get(), nullptr, cancelFlag.get(), nullptr, nullptr);
        }
        if (!index || (cancelFlag && cancelFlag->isOperationCanceled()))
        {
            result->isCanceled = true;
            return result;
        }
        result->index = index;

        PDFDocumentTextSearchOptions searchOptions;
        searchOptions.caseSensitive = options.isCaseSensitive;
        searchOptions.wholeWords = options.isWholeWords;
        const PDFDocumentTextSearchResult found = PDFDocumentTextSearch::find(*index, query, searchOptions, PDFAppEditContentFindController::MAXIMUM_DOCUMENT_MATCHES, cancelFlag.get());
        result->isCanceled = found.isCanceled;
        result->isTruncated = found.isTruncated;

        // One pass over the matches (at most MAXIMUM_DOCUMENT_MATCHES)
        for (const PDFDocumentTextSearchMatch& match : found.results)
        {
            ++result->pageCounts[match.pageIndex];
        }
    }
    catch (const PDFException&)
    {
        result->isCanceled = true;
    }
    return result;
}

// ---------------------------------------------------------------- PDFAppEditContentFindController

PDFAppEditContentFindController::PDFAppEditContentFindController(PDFAppEditContentContext* context, QObject* parent) :
    BaseClass(parent),
    PDFRetirable(this),
    m_context(context)
{
    if (!context)
    {
        return;
    }

    // The context and its children are foreign senders for a service (it is no part of their subtree)
    PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::pageChanged, this, &PDFAppEditContentFindController::onPageChanged);
    PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::containerChanged, this, &PDFAppEditContentFindController::onContainerChanged);
    PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::sessionReplaced, this, &PDFAppEditContentFindController::onSessionReplaced);
    PDFDeferredDeletion::connect(context->getOptions(), &PDFAppEditContentOptions::changed, this, &PDFAppEditContentFindController::onOptionChanged);
    connectSession();
}

PDFAppEditContentFindController::~PDFAppEditContentFindController()
{
    // The jobs are canceled, nobody waits for them
    stopCount();
    stopIndex();
}

void PDFAppEditContentFindController::retire()
{
    m_isRetired = true;
    m_isSearchQueued = false;
    m_isSelectQueued = false;
    m_isCountSliceQueued = false;
    m_replacePages.clear();
    m_replaceOrder.clear();
    m_replaceRequest.reset();
    m_isReplaceWaitingForCount = false;
    m_isReplaceWaitingForSlices = false;
    m_waitingMove = 0;
    stopCount();
    stopIndex();
    m_indexDocument.reset();
}

void PDFAppEditContentFindController::connectSession()
{
    PDFContentEditSession* session = m_context ? m_context->getSession() : nullptr;
    if (!session)
    {
        return;
    }
    PDFDeferredDeletion::connect(session, &PDFContentEditSession::modelChanged, this, &PDFAppEditContentFindController::onModelChanged);
    PDFDeferredDeletion::connect(session, &PDFContentEditSession::editorStateChanged, this, &PDFAppEditContentFindController::onEditorStateChanged);
    PDFDeferredDeletion::connect(session, &PDFContentEditSession::containerLoaded, this, &PDFAppEditContentFindController::onContainerLoaded);
    PDFDeferredDeletion::connect(session, &PDFContentEditSession::containerFailed, this, &PDFAppEditContentFindController::onContainerFailed);
}

bool PDFAppEditContentFindController::isPanelVisible() const
{
    return m_context && m_context->getOptions()->getBool(QString::fromLatin1(OPTION_PANEL_SHOWN));
}

void PDFAppEditContentFindController::setPanelVisible(bool isVisible)
{
    // The option emits changed (the toolbar, the panel and this controller follow it)
    if (m_context)
    {
        m_context->getOptions()->setValue(QString::fromLatin1(OPTION_PANEL_SHOWN), isVisible);
    }
}

void PDFAppEditContentFindController::showAndFocus()
{
    QPointer<PDFAppEditContentFindController> guard(this);
    setPanelVisible(true);
    if (guard)
    {
        Q_EMIT focusRequested();
    }
}

void PDFAppEditContentFindController::setQuery(const QString& query)
{
    if (m_query == query)
    {
        return;
    }

    // A new query drops the old count (owner 2026-11-28) and a pending Replace All of the old one (R11-1)
    m_query = query;
    m_resultText.clear();
    m_sessionCounts.clear();
    m_currentIndex = -1;
    m_pendingMove = 0;
    cancelReplace();
    startCount();
    scheduleSearch();
    Q_EMIT changed();
}

void PDFAppEditContentFindController::setReplacement(const QString& replacement)
{
    if (m_replacement == replacement)
    {
        return;
    }
    m_replacement = replacement;
    cancelReplace();
    Q_EMIT changed();
}

bool PDFAppEditContentFindController::cancelReplace()
{
    m_waitingMove = 0;
    if (!isReplacing() && !m_isReplaceWaitingForCount && !m_replaceRequest)
    {
        m_isReplaceWaitingForSlices = false;
        return false;
    }

    // R11-1: the pages already requested load on (they are pages of the session), nothing is replaced
    m_replacePages.clear();
    m_replaceOrder.clear();
    m_replaceTotal = 0;
    m_isReplaceWaitingForCount = false;
    m_isReplaceWaitingForSlices = false;
    m_replaceRequest.reset();
    m_resultText = tr("Replace All was stopped, because the search was changed. Press Replace All again to replace the matches of the new search.");
    return true;
}

PDFContentTextSearchOptions PDFAppEditContentFindController::getSearchOptions() const
{
    PDFContentTextSearchOptions options;
    if (m_context)
    {
        options.isCaseSensitive = m_context->getOptions()->getBool(QString::fromLatin1(OPTION_MATCH_CASE));
        options.isWholeWords = m_context->getOptions()->getBool(QString::fromLatin1(OPTION_WHOLE_WORDS));
    }
    return options;
}

bool PDFAppEditContentFindController::isAllPages() const
{
    return m_context && m_context->getOptions()->getBool(QString::fromLatin1(OPTION_ALL_PAGES));
}

void PDFAppEditContentFindController::setMatchCase(bool isMatchCase)
{
    if (m_context)
    {
        m_context->getOptions()->setValue(QString::fromLatin1(OPTION_MATCH_CASE), isMatchCase);
    }
}

void PDFAppEditContentFindController::setWholeWords(bool isWholeWords)
{
    if (m_context)
    {
        m_context->getOptions()->setValue(QString::fromLatin1(OPTION_WHOLE_WORDS), isWholeWords);
    }
}

void PDFAppEditContentFindController::setAllPages(bool isAllPages)
{
    if (m_context)
    {
        m_context->getOptions()->setValue(QString::fromLatin1(OPTION_ALL_PAGES), isAllPages);
    }
}

QString PDFAppEditContentFindController::getCounterText() const
{
    using H = PDFAppEditContentFindHelper;
    const QString note = tr("A replacement keeps the font and the position of its line; the rest of the line moves.");

    if (isReplacing())
    {
        const size_t loaded = m_replaceTotal - m_replacePages.size();
        return tr("Loading the pages with matches: %1 of %2.").arg(H::formatNumber(qint64(loaded)), H::formatNumber(qint64(m_replaceTotal)));
    }
    if (m_isReplaceWaitingForCount || m_isReplaceWaitingForSlices)
    {
        return tr("Counting the matches in the document…");
    }
    if (!m_resultText.isEmpty())
    {
        return m_resultText;
    }
    if (m_query.trimmed().isEmpty())
    {
        return note;
    }

    if (m_matches.empty() && m_documentCount && *m_documentCount == 0)
    {
        return tr("No match in the document.") + QLatin1Char(' ') + note;
    }

    QString line = m_matches.empty() ? tr("No match on this page")
                                     : tr("Match %1 of %2 on this page").arg(H::formatNumber(m_currentIndex + 1), H::formatNumber(qint64(m_matches.size())));
    if (m_documentCount)
    {
        line += QStringLiteral(" · ");
        line += m_isDocumentCountTruncated ? tr("more than %1 in the document").arg(H::formatNumber(*m_documentCount)) : tr("%1 in the document").arg(H::formatNumber(*m_documentCount));
    }
    return line + QStringLiteral(". ") + note;
}

QString PDFAppEditContentFindController::getMatchText() const
{
    // The same words as the counter line (getCounterText)
    using H = PDFAppEditContentFindHelper;
    if (m_currentIndex < 0 || m_matches.empty())
    {
        return QString();
    }
    return tr("Match %1 of %2 on this page").arg(H::formatNumber(m_currentIndex + 1), H::formatNumber(qint64(m_matches.size())));
}

void PDFAppEditContentFindController::scheduleSearch()
{
    // R11-14: only while the panel is shown (it is searched again, when it opens)
    if (m_isSearchQueued || m_isRetired || !isPanelVisible())
    {
        return;
    }
    m_isSearchQueued = true;
    QMetaObject::invokeMethod(this, &PDFAppEditContentFindController::onSearchQueued, Qt::QueuedConnection);
}

void PDFAppEditContentFindController::onSearchQueued()
{
    if (!m_isSearchQueued || m_isRetired)
    {
        return;
    }
    searchNow();
}

void PDFAppEditContentFindController::searchNow()
{
    m_isSearchQueued = false;
    search();
    updateDocumentCount();
    const bool isPageSearched = m_context && m_context->getContainer() != nullptr;

    // The move of Next / Previous over the pages ends from here (the last call: it may switch the page)
    QPointer<PDFAppEditContentFindController> guard(this);
    Q_EMIT changed();
    if (guard)
    {
        finishPendingMove(isPageSearched);
    }
}

void PDFAppEditContentFindController::finishPendingMove(bool isPageSearched)
{
    if (m_pendingMove == 0 || !isPageSearched || m_isRetired)
    {
        return;
    }

    const int direction = m_pendingMove;
    m_pendingMove = 0;
    if (!m_matches.empty())
    {
        // R11-5: the first / last match of the new page is selected and brought into view, from the event loop (the
        // slots of the selection may close the tool)
        m_moveHops = 0;
        if (!m_isSelectQueued)
        {
            m_isSelectQueued = true;
            QMetaObject::invokeMethod(this, &PDFAppEditContentFindController::onSelectQueued, Qt::QueuedConnection);
        }
        return;
    }

    // R11-4: the index of the document counted a match the page search does not find (text the model does not build):
    // Next goes on to the next page with a match (the page is counted from the session now), bounded by the page count
    const PDFDocument* document = m_context->getSession()->getDocument();
    const int pageCount = document ? int(document->getCatalog()->getPageCount()) : 0;
    if (++m_moveHops > pageCount)
    {
        m_moveHops = 0;
        return;
    }
    if (moveToPage(direction))
    {
        Q_EMIT changed();
    }
}

void PDFAppEditContentFindController::onSelectQueued()
{
    if (!m_isSelectQueued || m_isRetired)
    {
        return;
    }
    m_isSelectQueued = false;

    QPointer<PDFAppEditContentFindController> guard(this);
    selectCurrent();
    if (guard)
    {
        Q_EMIT changed();
    }
}

std::vector<PDFContentTextSearchMatch> PDFAppEditContentFindController::findInContainer(const PDFContentContainerPointer& container)
{
    return findInContainer(container, m_query, getSearchOptions());
}

std::vector<PDFContentTextSearchMatch> PDFAppEditContentFindController::findInContainer(const PDFContentContainerPointer& container, const QString& query, const PDFContentTextSearchOptions& options)
{
    if (!container || !m_context || query.trimmed().isEmpty())
    {
        return { };
    }

    // R11-4: the text of the container and of the forms it uses (the hidden text objects and form uses left out); a
    // form the session has not loaded yet is requested once - its containerLoaded searches again
    std::vector<PDFContentContainerKey> missingForms;
    ++m_containerSearchCount;
    std::vector<PDFContentTextSearchMatch> matches = PDFContentTextSearch::findInSession(m_context->getSession(), container->getKey(), query, options, MAXIMUM_PAGE_MATCHES, &missingForms, nullptr);
    for (const PDFContentContainerKey& form : missingForms)
    {
        if (m_requestedForms.insert(form).second)
        {
            m_context->getSession()->requestContainer(form);
        }
    }
    return matches;
}

void PDFAppEditContentFindController::search()
{
    const PDFContentContainerPointer container = m_context ? m_context->getContainer() : PDFContentContainerPointer();
    const int previousIndex = m_currentIndex;
    m_matches = findInContainer(container);
    m_matchesKey = container ? container->getKey() : PDFContentContainerKey();
    m_matchesVersion = container ? container->getVersion() : 0;

    // R11-4: a page shown once counts from the session from now on (its forms, the rules of the page search)
    if (container && m_matchesKey.kind == PDFContentContainerKey::Kind::Page)
    {
        m_loadedPages.insert(m_matchesKey.pageIndex);
    }

    if (m_matches.empty())
    {
        m_currentIndex = -1;
    }
    else if (m_pendingMove > 0)
    {
        m_currentIndex = 0;
    }
    else if (m_pendingMove < 0)
    {
        m_currentIndex = int(m_matches.size()) - 1;
    }
    else
    {
        m_currentIndex = std::clamp(previousIndex, 0, int(m_matches.size()) - 1);
    }
}

int PDFAppEditContentFindController::getFormMatchCount() const
{
    int count = 0;
    for (const PDFContentTextSearchMatch& match : m_matches)
    {
        count += match.isInForm() ? 1 : 0;
    }
    return count;
}

QString PDFAppEditContentFindController::getStatusText() const
{
    using H = PDFAppEditContentFindHelper;
    if (!isPanelVisible())
    {
        return QString();
    }

    // Frame -text-find-replace: "Find and Replace · match 2 of 5 on this page · Enter goes to the next match"
    const QString title = tr("Find and Replace");
    if (m_query.trimmed().isEmpty())
    {
        return title;
    }
    if (m_matches.empty())
    {
        return title + QStringLiteral(" · ") + tr("no match on this page");
    }
    return title + QStringLiteral(" · ") + tr("match %1 of %2 on this page").arg(H::formatNumber(std::max(m_currentIndex, 0) + 1), H::formatNumber(qint64(m_matches.size()))) +
           QStringLiteral(" · ") + tr("Enter goes to the next match");
}

QString PDFAppEditContentFindController::getFormMatchesKeptText(int count)
{
    if (count <= 0)
    {
        return QString();
    }
    return PDFAppEditContentFindHelper::plural(count, QT_TR_NOOP("%Ln match in forms was kept. Enter the form to change it."), QT_TR_NOOP("%Ln matches in forms were kept. Enter the form to change them."));
}

void PDFAppEditContentFindController::stopCount()
{
    if (m_cancelFlag)
    {
        m_cancelFlag->cancel();
        m_cancelFlag.reset();
    }

    // The watcher does not wait for the worker; its result is not wanted
    if (Watcher* watcher = m_watcher.data())
    {
        m_watcher = nullptr;
        watcher->disconnect(this);
        watcher->deleteLater();
    }
}

void PDFAppEditContentFindController::startCount()
{
    stopCount();
    m_hasIndexCounts = false;
    m_indexCounts.clear();
    m_isIndexCountTruncated = false;
    m_documentCount.reset();
    m_isDocumentCountTruncated = false;

    if (!m_context || m_isRetired || m_query.trimmed().isEmpty() || m_query.size() > PDFDocumentTextSearch::MAXIMUM_QUERY_LENGTH || m_isIndexFailed)
    {
        return;
    }

    // R11-14: the index of the original document is built by a job of its own, which a new query does not cancel; the
    // count starts, when it is there
    if (!m_index)
    {
        startIndex();
        return;
    }

    // One job of a worker (owner 2026-11-09: one asynchronous job may be QtConcurrent::run): copies of plain values,
    // the document, the index and the flag only - the job knows no QObject
    m_cancelFlag = std::make_shared<PDFAppCancelFlag>();
    Watcher* watcher = new Watcher(this);
    m_watcher = watcher;
    connect(watcher, &Watcher::finished, this, &PDFAppEditContentFindController::onCountFinished);
    const PDFDocumentPointer document = m_indexDocument ? m_indexDocument : m_context->getDocumentPointer();
    watcher->setFuture(QtConcurrent::run(&PDFAppEditContentFind::count, document, m_index, m_query, getSearchOptions(), m_cancelFlag));
}

std::shared_ptr<const PDFDocumentTextIndex> PDFAppEditContentFindController::buildIndex(PDFDocumentPointer document, std::shared_ptr<PDFAppCancelFlag> cancelFlag)
{
    // A worker: plain values and shared pointers only; a page, which cannot be read, gives no index
    if (!document)
    {
        return nullptr;
    }
    try
    {
        return PDFDocumentTextIndex::build(document.get(), nullptr, cancelFlag.get(), nullptr, nullptr);
    }
    catch (const PDFException&)
    {
        return nullptr;
    }
}

void PDFAppEditContentFindController::startIndex()
{
    if (m_indexWatcher || !m_context || m_isRetired)
    {
        return;
    }

    // One job (QtConcurrent::run, owner 2026-11-09) per document and revision of the replaced objects of the session
    // (R12-6: the document with them set, so the pages never loaded read what the session shows); canceled by retire, a
    // new session and a change of that revision
    PDFContentEditSession* session = m_context->getSession();
    m_indexBuildRevision = session->getReplacedObjectsRevision();
    m_indexDocument = session->getDocumentWithReplacedObjects();
    m_indexCancelFlag = std::make_shared<PDFAppCancelFlag>();
    IndexWatcher* watcher = new IndexWatcher(this);
    m_indexWatcher = watcher;
    connect(watcher, &IndexWatcher::finished, this, &PDFAppEditContentFindController::onIndexFinished);
    watcher->setFuture(QtConcurrent::run(&PDFAppEditContentFindController::buildIndex, m_indexDocument, m_indexCancelFlag));
}

void PDFAppEditContentFindController::stopIndex()
{
    if (m_indexCancelFlag)
    {
        m_indexCancelFlag->cancel();
        m_indexCancelFlag.reset();
    }
    if (IndexWatcher* watcher = m_indexWatcher.data())
    {
        m_indexWatcher = nullptr;
        watcher->disconnect(this);
        watcher->deleteLater();
    }
}

void PDFAppEditContentFindController::onIndexFinished()
{
    std::shared_ptr<const PDFDocumentTextIndex> index;
    const bool isCanceled = m_indexCancelFlag && m_indexCancelFlag->isOperationCanceled();
    if (IndexWatcher* watcher = m_indexWatcher.data())
    {
        index = watcher->result();
        m_indexWatcher = nullptr;
        watcher->deleteLater();
    }
    m_indexCancelFlag.reset();
    if (m_isRetired || isCanceled)
    {
        return;
    }

    m_index = index;
    m_indexRevision = m_indexBuildRevision;
    m_isIndexFailed = !index;
    if (m_isIndexFailed)
    {
        // R11-19: Replace All, which waits for the count, says why nothing is replaced
        if (m_isReplaceWaitingForCount)
        {
            m_isReplaceWaitingForCount = false;
            m_replaceRequest.reset();
            m_resultText = tr("The matches in the document could not be counted. Use This page to replace the matches of the shown page.");
        }
        Q_EMIT changed();
        return;
    }

    // The count of the query of now (the last call: it emits)
    startCount();
    Q_EMIT changed();
}

void PDFAppEditContentFindController::onCountFinished()
{
    PDFAppEditContentFindCountPointer result;
    if (Watcher* watcher = m_watcher.data())
    {
        result = watcher->result();
        m_watcher = nullptr;
        watcher->deleteLater();
    }
    m_cancelFlag.reset();
    if (m_isRetired)
    {
        return;
    }

    if (result && result->index)
    {
        m_index = result->index;
    }
    if (result && !result->isCanceled)
    {
        m_indexCounts = result->pageCounts;
        m_isIndexCountTruncated = result->isTruncated;
        m_hasIndexCounts = true;
    }
    updateDocumentCount();

    if (m_isReplaceWaitingForCount)
    {
        m_isReplaceWaitingForCount = false;
        if (m_hasIndexCounts && m_replaceRequest)
        {
            // The values of the press (R11-1; a change of any of them canceled the wait)
            startReplaceLoad();
            return;
        }

        // R11-19: the count failed - nothing is replaced, and the counter says why
        m_replaceRequest.reset();
        m_resultText = tr("The matches in the document could not be counted. Use This page to replace the matches of the shown page.");
    }
    Q_EMIT changed();
}

qint64 PDFAppEditContentFindController::getSessionCount(PDFInteger pageIndex)
{
    PDFContentEditSession* session = m_context->getSession();
    const PDFContentContainerKey key = session->getPageKey(pageIndex);
    const PDFContentContainerPointer container = key.isValid() ? session->getContainer(key) : PDFContentContainerPointer();
    if (!container)
    {
        const auto it = m_indexCounts.find(pageIndex);
        return it != m_indexCounts.cend() ? it->second : 0;
    }
    if (key == m_matchesKey && container->getVersion() == m_matchesVersion)
    {
        return qint64(m_matches.size());
    }

    const auto it = m_sessionCounts.find(pageIndex);
    if (it != m_sessionCounts.cend() && it->second.first == container->getVersion())
    {
        return it->second.second;
    }
    const qint64 count = qint64(findInContainer(container).size());
    m_sessionCounts[pageIndex] = std::make_pair(container->getVersion(), count);
    return count;
}

void PDFAppEditContentFindController::updateDocumentCount()
{
    if (!m_context || !m_hasIndexCounts || m_query.trimmed().isEmpty())
    {
        m_documentCount.reset();
        return;
    }

    // The pages of the session (changed, loaded by Replace All, shown) count from their edited text, the others from
    // the original document: one pass over the pages of the count and over the pages of the session
    std::set<PDFInteger> sessionPages(m_loadedPages.cbegin(), m_loadedPages.cend());
    for (const PDFInteger page : m_context->getSession()->getDirtyPages())
    {
        sessionPages.insert(page);
    }
    if (m_context->getPageIndex() >= 0)
    {
        sessionPages.insert(m_context->getPageIndex());
    }

    qint64 total = 0;
    for (const auto& item : m_indexCounts)
    {
        if (!sessionPages.count(item.first))
        {
            total += item.second;
        }
    }

    // R11-14: a page of the session, whose count is not cached for its version, is searched; at most
    // SESSION_COUNT_SLICE of them in one turn of the event loop - the rest from the next one, the count stays unknown
    // until then
    size_t searched = 0;
    bool isComplete = true;
    for (const PDFInteger page : sessionPages)
    {
        const PDFContentContainerKey key = m_context->getSession()->getPageKey(page);
        const PDFContentContainerPointer container = key.isValid() ? m_context->getSession()->getContainer(key) : PDFContentContainerPointer();
        const auto it = m_sessionCounts.find(page);
        const bool isCached = !container || (key == m_matchesKey && container->getVersion() == m_matchesVersion) ||
                              (it != m_sessionCounts.cend() && it->second.first == container->getVersion());
        if (!isCached && searched >= SESSION_COUNT_SLICE)
        {
            isComplete = false;
            continue;
        }
        searched += isCached ? 0 : 1;
        total += getSessionCount(page);
    }

    if (!isComplete)
    {
        m_documentCount.reset();
        if (!m_isCountSliceQueued)
        {
            m_isCountSliceQueued = true;
            QMetaObject::invokeMethod(this, &PDFAppEditContentFindController::onCountSliceQueued, Qt::QueuedConnection);
        }
        return;
    }
    m_documentCount = total;
    m_isDocumentCountTruncated = m_isIndexCountTruncated;
}

void PDFAppEditContentFindController::onCountSliceQueued()
{
    if (!m_isCountSliceQueued || m_isRetired)
    {
        return;
    }
    m_isCountSliceQueued = false;
    updateDocumentCount();

    // R13-8: a move over the pages or a Replace All, which waited for the counts of the session pages, goes on now
    if (m_documentCount)
    {
        if (const int direction = std::exchange(m_waitingMove, 0); direction != 0)
        {
            QPointer<PDFAppEditContentFindController> guard(this);
            moveToPage(direction);
            if (!guard || m_isRetired)
            {
                return;
            }
        }
        if (std::exchange(m_isReplaceWaitingForSlices, false) && m_replaceRequest)
        {
            startReplaceLoad();
            return;
        }
    }
    Q_EMIT changed();
}

std::vector<PDFInteger> PDFAppEditContentFindController::getPagesWithMatches(bool* isComplete)
{
    std::set<PDFInteger> pages;
    *isComplete = true;
    if (!m_context)
    {
        return { };
    }

    std::set<PDFInteger> sessionPages(m_loadedPages.cbegin(), m_loadedPages.cend());
    for (const PDFInteger page : m_context->getSession()->getDirtyPages())
    {
        sessionPages.insert(page);
    }
    sessionPages.insert(m_context->getPageIndex());

    for (const auto& item : m_indexCounts)
    {
        if (item.second > 0 && !sessionPages.count(item.first))
        {
            pages.insert(item.first);
        }
    }
    // R13-8: only the counts known now (the page not loaded: the count of the job; the shown page: its matches; another
    // page of the session: its count cached for its version) - never a search of every session page in one turn
    PDFContentEditSession* session = m_context->getSession();
    for (const PDFInteger page : sessionPages)
    {
        if (page < 0)
        {
            continue;
        }
        const PDFContentContainerKey key = session->getPageKey(page);
        const PDFContentContainerPointer container = key.isValid() ? session->getContainer(key) : PDFContentContainerPointer();
        const auto it = m_sessionCounts.find(page);
        const bool isKnown = !container || (key == m_matchesKey && container->getVersion() == m_matchesVersion) ||
                             (it != m_sessionCounts.cend() && it->second.first == container->getVersion());
        if (!isKnown)
        {
            *isComplete = false;
            continue;
        }
        if (getSessionCount(page) > 0)
        {
            pages.insert(page);
        }
    }
    return std::vector<PDFInteger>(pages.cbegin(), pages.cend());
}

bool PDFAppEditContentFindController::moveToPage(int direction)
{
    if (!m_context || !isAllPages() || !m_hasIndexCounts)
    {
        return false;
    }

    // R13-8: the pages of the session without a known count are counted in slices first (one slice now); the move
    // waits for the rest (onCountSliceQueued goes on with it), as Replace All waits for the count
    bool isComplete = true;
    std::vector<PDFInteger> pages = getPagesWithMatches(&isComplete);
    if (!isComplete)
    {
        updateDocumentCount();
        pages = getPagesWithMatches(&isComplete);
        if (!isComplete)
        {
            m_waitingMove = direction;
            return true;
        }
    }
    const PDFInteger current = m_context->getPageIndex();
    PDFInteger target = -1;
    if (direction > 0)
    {
        const auto it = std::upper_bound(pages.cbegin(), pages.cend(), current);
        target = it != pages.cend() ? *it : (pages.empty() ? -1 : pages.front());
    }
    else
    {
        const auto it = std::lower_bound(pages.cbegin(), pages.cend(), current);
        target = it != pages.cbegin() ? *std::prev(it) : (pages.empty() ? -1 : pages.back());
    }
    if (target < 0 || target == current)
    {
        return false;
    }

    // The switch is a request: the GUI applies the rules of a switch (zadani_gui.md 4.27)
    m_pendingMove = direction;
    m_context->requestPage(target);
    return true;
}

void PDFAppEditContentFindController::selectCurrent()
{
    if (!m_context || m_currentIndex < 0 || size_t(m_currentIndex) >= m_matches.size())
    {
        return;
    }

    const PDFContentTextSearchMatch& match = m_matches[size_t(m_currentIndex)];
    const QRectF pageRectangle = PDFAppEditContentFindHelper::getToPage(m_context.data(), m_matchesKey).mapRect(match.boundingRect);
    if (PDFAppEditContentView* view = m_context->getView())
    {
        view->ensureVisible(pageRectangle);
    }

    // The text object of the match is the selection (the card Selection and the card Text show it); a match inside of a
    // form selects the use of the form (R11-4: the text of the form is another container). The slots of the selection
    // may close the tool.
    if (!match.parts.empty())
    {
        m_context->getSelection()->setNode(PDFContentNodeReference{ m_matchesKey, match.isInForm() ? match.formUse : match.parts.front().textObject });
    }
}

void PDFAppEditContentFindController::findNext()
{
    QPointer<PDFAppEditContentFindController> guard(this);
    m_moveHops = 0;
    if (m_matches.empty() || m_currentIndex + 1 >= int(m_matches.size()))
    {
        if (moveToPage(+1))
        {
            Q_EMIT changed();
            return;
        }
        if (m_matches.empty())
        {
            return;
        }
        m_currentIndex = 0;
    }
    else
    {
        ++m_currentIndex;
    }

    selectCurrent();
    if (guard)
    {
        Q_EMIT changed();
    }
}

void PDFAppEditContentFindController::findPrevious()
{
    QPointer<PDFAppEditContentFindController> guard(this);
    m_moveHops = 0;
    if (m_matches.empty() || m_currentIndex <= 0)
    {
        if (moveToPage(-1))
        {
            Q_EMIT changed();
            return;
        }
        if (m_matches.empty())
        {
            return;
        }
        m_currentIndex = int(m_matches.size()) - 1;
    }
    else
    {
        --m_currentIndex;
    }

    selectCurrent();
    if (guard)
    {
        Q_EMIT changed();
    }
}

bool PDFAppEditContentFindController::canReplace() const
{
    return m_context && m_context->isEditingAllowed() && !m_query.trimmed().isEmpty() && !isReplacing() && !m_isReplaceWaitingForCount && !m_isReplaceWaitingForSlices;
}

int PDFAppEditContentFindController::replaceMatches(const PDFContentContainerKey& key, const std::vector<PDFContentTextSearchMatch>& matches, const QString& replacement, int* skipped, int* formSkipped, bool* isAlive)
{
    *isAlive = true;

    // A match in a text, which the user may not change (the lock, R7-4), is kept; a match inside of a form is kept too
    // (R11-4: a replacement there changes every page using the form - the user enters the form for it)
    std::vector<PDFContentTextSearchMatch> changeable;
    std::set<std::pair<PDFContentNodeId, qsizetype>> firstParts;
    for (const PDFContentTextSearchMatch& match : matches)
    {
        if (match.isInForm())
        {
            ++*formSkipped;
            continue;
        }

        bool isChangeable = !match.parts.empty();
        for (const PDFContentTextSearchPart& part : match.parts)
        {
            isChangeable = isChangeable && PDFAppEditContentFindHelper::isChangeable(m_context.data(), PDFContentNodeReference{ key, part.textObject });
        }
        if (!isChangeable)
        {
            ++*skipped;
            continue;
        }
        firstParts.emplace(match.parts.front().textObject, match.parts.front().textStart);
        changeable.push_back(match);
    }

    // R11-9: one command per text object, which replaces all its parts (the model built once; getReplacementOrder gives
    // the parts of one object together)
    QPointer<PDFAppEditContentFindController> guard(this);
    QPointer<PDFAppEditContentContext> context(m_context);
    int replaced = 0;
    const std::vector<std::pair<PDFContentTextSearchPart, QString>> order = PDFContentTextSearch::getReplacementOrder(changeable, replacement);
    context->beginMacro(tr("Replace"));
    for (size_t begin = 0; begin < order.size();)
    {
        size_t end = begin + 1;
        while (end < order.size() && order[end].first.textObject == order[begin].first.textObject)
        {
            ++end;
        }
        const std::vector<std::pair<PDFContentTextSearchPart, QString>> parts(order.begin() + qsizetype(begin), order.begin() + qsizetype(end));
        begin = end;

        std::vector<bool> isIncluded;
        const PDFContentCommandPointer command = PDFContentTextSearch::createReplaceCommand(context->getSession(), key, parts, &isIncluded, nullptr);
        if (!command)
        {
            continue;
        }

        const bool isApplied = context->execute(command);
        if (!guard || !context || PDFDeferredDeletion::isRetired(context.data()))
        {
            *isAlive = false;
            return replaced;
        }
        for (size_t i = 0; isApplied && i < parts.size(); ++i)
        {
            if (isIncluded[i] && firstParts.count(std::make_pair(parts[i].first.textObject, parts[i].first.textStart)))
            {
                ++replaced;
            }
        }
    }
    context->endMacro();
    return replaced;
}

bool PDFAppEditContentFindController::checkReplacement(const ReplaceRequest& request, const std::vector<PDFContentTextSearchMatch>& matches)
{
    // R11-6, zadani_overeni.md 6.2: a control or a bidirectional character is never written - the action stops before
    // any page is loaded
    for (const uint codePoint : request.replacement.toUcs4())
    {
        if (codePoint != U'\n' && PDFContentTextModel::isRefusedCharacter(char32_t(codePoint)))
        {
            setResultText(tr("The replacement has a control or a direction character, which cannot be written into the page. Remove it from Replace with and press Replace again."));
            return false;
        }
    }
    if (request.replacement.isEmpty() || !m_context)
    {
        return true;
    }

    // The fonts of the matches on this page: the replacement classified once per text object of a match; the notices of
    // the typing editor (one text for both)
    std::optional<char32_t> fallback;
    std::optional<char32_t> withoutFont;
    QString fallbackFont;
    QString missingFont;
    PDFAppEditContentFindHelper::classifyReplacement(m_context->getSession(), m_matchesKey, request.replacement, matches, &fallback, &fallbackFont, &withoutFont, &missingFont);
    showEncodingNotice(fallback, fallbackFont, withoutFont, missingFont);
    return true;
}

void PDFAppEditContentFindController::showEncodingNotice(const std::optional<char32_t>& fallback, const QString& fallbackFont, const std::optional<char32_t>& withoutFont, const QString& missingFont)
{
    // A character without a font wins (an error), else the first one in a fallback font (a warning)
    if (!m_context)
    {
        return;
    }
    if (withoutFont)
    {
        m_context->showNotice(PDFAppEditContentTextEditor::createEncodingNotice(PDFContentTextEncoding::WithoutFont, *withoutFont, missingFont));
    }
    else if (fallback)
    {
        m_context->showNotice(PDFAppEditContentTextEditor::createEncodingNotice(PDFContentTextEncoding::Fallback, *fallback, fallbackFont));
    }
}

void PDFAppEditContentFindController::setResultText(const QString& text)
{
    m_resultText = text;
}

void PDFAppEditContentFindController::replaceCurrent()
{
    if (!canReplace() || m_currentIndex < 0 || size_t(m_currentIndex) >= m_matches.size())
    {
        return;
    }

    const PDFContentTextSearchMatch match = m_matches[size_t(m_currentIndex)];
    const PDFContentContainerKey key = m_matchesKey;
    const ReplaceRequest request{ m_query, m_replacement, getSearchOptions() };
    if (!checkReplacement(request, { match }))
    {
        Q_EMIT changed();
        return;
    }

    int skipped = 0;
    int formSkipped = 0;
    bool isAlive = true;
    replaceMatches(key, { match }, request.replacement, &skipped, &formSkipped, &isAlive);
    if (!isAlive)
    {
        return;
    }

    if (formSkipped > 0)
    {
        setResultText(getFormMatchesKeptText(formSkipped));
    }
    else
    {
        setResultText(skipped > 0 ? tr("The match is in a locked text or in a text, which cannot be edited, and was kept.") : QString());
    }
    search();

    // The next match behind the replaced text becomes current (a replacement, which contains the query, is not found again)
    const PDFContentTextSearchPart& first = match.parts.front();
    const qsizetype end = first.textStart + (skipped > 0 || formSkipped > 0 ? first.textLength : request.replacement.size());
    bool isObjectSeen = false;
    for (size_t i = 0; i < m_matches.size(); ++i)
    {
        const PDFContentTextSearchPart& part = m_matches[i].parts.front();
        if (m_matches[i].container == match.container && part.textObject == first.textObject)
        {
            isObjectSeen = true;
            if (part.textStart >= end)
            {
                m_currentIndex = int(i);
                break;
            }
        }
        else if (isObjectSeen)
        {
            m_currentIndex = int(i);
            break;
        }
    }
    updateDocumentCount();
    Q_EMIT changed();
}

void PDFAppEditContentFindController::replaceAll()
{
    if (!canReplace())
    {
        return;
    }

    // R11-1: the query, the replacement and the options of the press (a change of any of them cancels a pending
    // Replace All); R11-6: a refused character stops it before any page is loaded
    const ReplaceRequest request{ m_query, m_replacement, getSearchOptions() };
    const PDFContentContainerPointer container = m_context->getContainer();
    const std::vector<PDFContentTextSearchMatch> matches = findInContainer(container, request.query, request.options);
    if (!checkReplacement(request, matches))
    {
        Q_EMIT changed();
        return;
    }

    if (!isAllPages())
    {
        int skipped = 0;
        int formSkipped = 0;
        bool isAlive = true;
        const int replaced = replaceMatches(container ? container->getKey() : PDFContentContainerKey(), matches, request.replacement, &skipped, &formSkipped, &isAlive);
        if (!isAlive)
        {
            return;
        }
        QString text = PDFAppEditContentFindHelper::getReplacedText(replaced, skipped);
        if (formSkipped > 0)
        {
            text += QLatin1Char(' ') + getFormMatchesKeptText(formSkipped);
        }
        setResultText(text);
        search();
        updateDocumentCount();
        Q_EMIT changed();
        return;
    }

    // All pages: the count tells the pages with a match; it is waited for
    m_replaceRequest = request;
    if (!m_hasIndexCounts)
    {
        m_isReplaceWaitingForCount = true;
        if (!m_watcher)
        {
            startCount();
        }
        Q_EMIT changed();
        return;
    }
    startReplaceLoad();
}

void PDFAppEditContentFindController::startReplaceLoad()
{
    // The pages are loaded first (the progress is the counter line); the replacement runs from the event loop when the
    // last one is there. Bound: the pages with a match (at most the page count).
    PDFContentEditSession* session = m_context->getSession();
    bool isComplete = true;
    std::vector<PDFInteger> pages = getPagesWithMatches(&isComplete);
    if (!isComplete)
    {
        // R13-8: the pages of the session without a known count are counted in slices first (onCountSliceQueued goes on)
        updateDocumentCount();
        pages = getPagesWithMatches(&isComplete);
        if (!isComplete)
        {
            m_isReplaceWaitingForSlices = true;
            Q_EMIT changed();
            return;
        }
    }
    m_replaceOrder.clear();
    m_replacePages.clear();
    for (const PDFInteger page : pages)
    {
        const PDFContentContainerKey key = session->getPageKey(page);
        if (!key.isValid())
        {
            continue;
        }
        m_replaceOrder.push_back(key);
        if (!session->getContainer(key))
        {
            m_replacePages.insert(key);
        }
    }
    m_replaceTotal = m_replaceOrder.size();
    if (m_replaceOrder.empty())
    {
        m_replaceRequest.reset();
        setResultText(tr("No match in the document."));
        Q_EMIT changed();
        return;
    }

    const std::set<PDFContentContainerKey> requested = m_replacePages;
    if (requested.empty())
    {
        QMetaObject::invokeMethod(this, &PDFAppEditContentFindController::finishReplaceAll, Qt::QueuedConnection);
    }
    for (const PDFContentContainerKey& key : requested)
    {
        session->requestContainer(key);
    }
    Q_EMIT changed();
}

void PDFAppEditContentFindController::onContainerLoaded(const PDFContentContainerKey& key)
{
    // R11-4: a form of the shown page is there - its text is searched (from the event loop)
    if (key.kind != PDFContentContainerKey::Kind::Page)
    {
        m_sessionCounts.clear();
        scheduleSearch();
    }

    if (m_replacePages.erase(key) == 0)
    {
        return;
    }
    if (key.kind == PDFContentContainerKey::Kind::Page)
    {
        m_loadedPages.insert(key.pageIndex);
    }

    // Not inside of the signal of the session: the commands run from the event loop
    if (m_replacePages.empty())
    {
        QMetaObject::invokeMethod(this, &PDFAppEditContentFindController::finishReplaceAll, Qt::QueuedConnection);
    }
    Q_EMIT changed();
}

void PDFAppEditContentFindController::onContainerFailed(const PDFContentContainerKey& key, const QString& errorText)
{
    Q_UNUSED(errorText);
    if (m_replacePages.erase(key) == 0)
    {
        return;
    }
    if (m_replacePages.empty())
    {
        QMetaObject::invokeMethod(this, &PDFAppEditContentFindController::finishReplaceAll, Qt::QueuedConnection);
    }
    Q_EMIT changed();
}

void PDFAppEditContentFindController::finishReplaceAll()
{
    if (m_isRetired || !m_context || m_replaceOrder.empty() || !m_replacePages.empty() || !m_replaceRequest)
    {
        return;
    }

    // One macro over every page with a match (zadani_jadro.md 4.7); a page, which failed to load, is left out. The
    // query, the replacement and the options are those of the press (R11-1).
    const ReplaceRequest request = *m_replaceRequest;
    m_replaceRequest.reset();
    const std::vector<PDFContentContainerKey> order = std::move(m_replaceOrder);
    m_replaceOrder.clear();
    QPointer<PDFAppEditContentFindController> guard(this);
    QPointer<PDFAppEditContentContext> context(m_context);

    // The matches of every page first (a page does not change another one), then R11-6: the replacement classified at
    // the matches of each page before anything is written - the first character, which goes to a fallback font or has
    // no font on any page, shows its notice (foreign code: guarded)
    std::vector<std::pair<PDFContentContainerKey, std::vector<PDFContentTextSearchMatch>>> pageMatches;
    std::optional<char32_t> fallback;
    std::optional<char32_t> withoutFont;
    QString fallbackFont;
    QString missingFont;
    for (const PDFContentContainerKey& key : order)
    {
        const PDFContentContainerPointer container = context->getSession()->getContainer(key);
        if (!container || container->isReadOnly())
        {
            continue;
        }
        pageMatches.emplace_back(key, findInContainer(container, request.query, request.options));
        if (!request.replacement.isEmpty())
        {
            PDFAppEditContentFindHelper::classifyReplacement(context->getSession(), key, request.replacement, pageMatches.back().second, &fallback, &fallbackFont, &withoutFont, &missingFont);
        }
    }
    showEncodingNotice(fallback, fallbackFont, withoutFont, missingFont);
    if (!guard || m_isRetired || !context || PDFDeferredDeletion::isRetired(context.data()))
    {
        return;
    }

    int replaced = 0;
    int skipped = 0;
    int formSkipped = 0;
    context->beginMacro(tr("Replace All"));
    for (const auto& [key, matches] : pageMatches)
    {
        bool isAlive = true;
        replaced += replaceMatches(key, matches, request.replacement, &skipped, &formSkipped, &isAlive);
        if (!isAlive)
        {
            return;
        }
    }
    context->endMacro();

    QString text = PDFAppEditContentFindHelper::getReplacedText(replaced, skipped);
    if (formSkipped > 0)
    {
        text += QLatin1Char(' ') + getFormMatchesKeptText(formSkipped);
    }
    setResultText(text);
    search();
    updateDocumentCount();
    Q_EMIT changed();
}

void PDFAppEditContentFindController::onOptionChanged(const QString& name)
{
    if (name == QLatin1String(OPTION_MATCH_CASE) || name == QLatin1String(OPTION_WHOLE_WORDS))
    {
        m_resultText.clear();
        m_sessionCounts.clear();
        cancelReplace();
        startCount();
        scheduleSearch();
        Q_EMIT changed();
    }
    else if (name == QLatin1String(OPTION_ALL_PAGES))
    {
        // R11-1: the scope of a pending Replace All changed
        m_resultText.clear();
        cancelReplace();
        Q_EMIT changed();
    }
    else if (name == QLatin1String(OPTION_PANEL_SHOWN))
    {
        // R11-1: the close of the panel cancels a pending Replace All; R11-14: the search runs only while the panel is
        // shown, and again when it opens
        m_resultText.clear();
        if (!isPanelVisible())
        {
            cancelReplace();
        }
        else
        {
            scheduleSearch();
            if (!m_query.trimmed().isEmpty() && !m_hasIndexCounts && !isCounting())
            {
                startCount();
            }
        }
        Q_EMIT changed();
    }
}

void PDFAppEditContentFindController::onPageChanged()
{
    // A move waiting for the counts belongs to the page it started from
    m_waitingMove = 0;
    m_resultText.clear();
    scheduleSearch();
}

void PDFAppEditContentFindController::onContainerChanged()
{
    scheduleSearch();
}

void PDFAppEditContentFindController::onSessionReplaced()
{
    // A new version of the document: its index, its counts and the pages of Replace All belong to the old one
    stopIndex();
    m_index.reset();
    m_indexDocument.reset();
    m_indexRevision = 0;
    m_indexBuildRevision = 0;
    m_isIndexFailed = false;
    m_sessionCounts.clear();
    m_loadedPages.clear();
    m_requestedForms.clear();
    m_replacePages.clear();
    m_replaceOrder.clear();
    m_replaceRequest.reset();
    m_isReplaceWaitingForCount = false;
    connectSession();
    startCount();
    scheduleSearch();
}

void PDFAppEditContentFindController::onModelChanged(const PDFContentChange& change)
{
    // Every change may change the matches of the shown page or the count of a changed page (by version); searched from
    // the event loop, never inside of the signal. A change of a form is no version of the pages using it (R11-4): the
    // cached counts go.
    for (const PDFContentContainerKey& key : change.containers)
    {
        if (key.kind != PDFContentContainerKey::Kind::Page)
        {
            m_sessionCounts.clear();
            break;
        }
    }

    // R12-6: the table of the replaced objects changed (a Unicode value of a glyph, its undo): the index of the pages
    // never loaded reads the old values - it is built again from the document with the new table, then counted again
    const PDFContentEditSession* session = m_context ? m_context->getSession() : nullptr;
    const quint64 indexRevision = m_indexWatcher ? m_indexBuildRevision : m_indexRevision;
    if (session && (m_index || m_indexWatcher) && session->getReplacedObjectsRevision() != indexRevision && !m_isRetired)
    {
        stopIndex();
        m_index.reset();
        m_indexDocument.reset();
        m_isIndexFailed = false;
        startCount();
    }
    scheduleSearch();
}

void PDFAppEditContentFindController::onEditorStateChanged(const PDFContentNodeReference& node)
{
    // A reference without a node (a batch Lock / Hide) is a change of any node of its container: compared by the
    // container only. The hidden flags are no version of the container: the cached count of the page goes (of every
    // page for a form, R11-4).
    if (node.container.kind == PDFContentContainerKey::Kind::Page)
    {
        m_sessionCounts.erase(node.container.pageIndex);
    }
    else
    {
        m_sessionCounts.clear();
    }
    if (node.container == m_matchesKey || node.container.kind != PDFContentContainerKey::Kind::Page)
    {
        scheduleSearch();
    }
}

// ---------------------------------------------------------------- PDFAppEditContentFindPanel

PDFAppEditContentFindPanel::PDFAppEditContentFindPanel(PDFAppEditContentContext* context, QWidget* parent) :
    BaseClass(parent),
    m_context(context),
    m_controller(PDFAppEditContentFind::getController(context))
{
    setObjectName(QStringLiteral("editContentFindPanel"));
    PDFWidgetStyleProperties::set(this, PDFWidgetStyleProperties::POPOVER);
    setFixedWidth(PANEL_WIDTH);
    setFocusPolicy(Qt::NoFocus);

    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->setContentsMargins(PADDING, PADDING, PADDING, PADDING);
    layout->setSpacing(GAP);

    // head: Find and Replace + the close button (as the close of a notice, "Frames against the plan" 24)
    QHBoxLayout* head = new QHBoxLayout();
    head->setContentsMargins(0, 0, 0, 0);
    head->setSpacing(8);
    m_titleLabel = new PDFLabel(QString(), PDFThemeFonts::Role::BodySemiBold, PDFThemeColors::TextPrimary, this);
    head->addWidget(m_titleLabel, 1);
    PDFIconButton* closeButton = new PDFIconButton(QStringLiteral("x"), PDFIconButton::Size::TabClose, this);
    closeButton->setObjectName(QStringLiteral("editContentFindClose"));
    connect(closeButton, &QAbstractButton::clicked, this, &PDFAppEditContentFindPanel::onCloseClicked);
    m_closeButton = closeButton;
    head->addWidget(closeButton, 0, Qt::AlignTop);
    layout->addLayout(head);

    // field-Find, field-Replace with: the label above the field (Medium 12), 34 px, gap 4
    for (int i = 0; i < 2; ++i)
    {
        QVBoxLayout* field = new QVBoxLayout();
        field->setContentsMargins(0, 0, 0, 0);
        field->setSpacing(4);
        PDFLabel* label = new PDFLabel(QString(), PDFThemeFonts::Role::SmallMedium, PDFThemeColors::TextSecondary, this);
        PDFLineEdit* edit = new PDFLineEdit(this);
        edit->setFixedHeight(34);
        edit->setMaxLength(int(PDFContentTextSearch::MAXIMUM_QUERY_LENGTH));
        label->setBuddy(edit);
        field->addWidget(label);
        field->addWidget(edit);
        layout->addLayout(field);
        if (i == 0)
        {
            edit->setObjectName(QStringLiteral("editContentFindField"));
            m_findLabel = label;
            m_findField = edit;
            connect(edit, &QLineEdit::textEdited, this, &PDFAppEditContentFindPanel::onFindEdited);
        }
        else
        {
            edit->setObjectName(QStringLiteral("editContentReplaceField"));
            m_replaceLabel = label;
            m_replaceField = edit;
            connect(edit, &QLineEdit::textEdited, this, &PDFAppEditContentFindPanel::onReplaceEdited);
        }
    }

    // options: Match case, Whole words (Filter chips 32 px, no icon in the frame; the check of an option, which is on)
    QHBoxLayout* options = new QHBoxLayout();
    options->setContentsMargins(0, 0, 0, 0);
    options->setSpacing(6);
    for (int i = 0; i < 2; ++i)
    {
        QPushButton* chip = new QPushButton(this);
        chip->setCheckable(true);
        chip->setAutoDefault(false);
        chip->setFixedHeight(32);
        PDFWidgetStyleProperties::set(chip, PDFWidgetStyleProperties::CHIP);
        PDFWidgetStyleProperties::set(chip, PDFWidgetStyleProperties::OPTION);
        options->addWidget(chip);
        if (i == 0)
        {
            chip->setObjectName(QStringLiteral("editContentFindMatchCase"));
            m_matchCaseChip = chip;
            connect(chip, &QPushButton::toggled, this, &PDFAppEditContentFindPanel::onMatchCaseToggled);
        }
        else
        {
            chip->setObjectName(QStringLiteral("editContentFindWholeWords"));
            m_wholeWordsChip = chip;
            connect(chip, &QPushButton::toggled, this, &PDFAppEditContentFindPanel::onWholeWordsToggled);
        }
    }
    options->addStretch(1);
    layout->addLayout(options);

    // scope: This page / All pages - a segmented control (owner 2026-11-28, "Frames against the plan" 23)
    PDFSegmentedControl* scope = new PDFSegmentedControl(this);
    scope->setObjectName(QStringLiteral("editContentFindScope"));
    scope->addSegment(QString(), QString(), QStringLiteral("editContentFindScopePage"));
    scope->addSegment(QString(), QString(), QStringLiteral("editContentFindScopeDocument"));
    connect(scope, &PDFSegmentedControl::currentIndexChanged, this, &PDFAppEditContentFindPanel::onScopeChanged);
    m_scopeControl = scope;
    QHBoxLayout* scopeRow = new QHBoxLayout();
    scopeRow->setContentsMargins(0, 0, 0, 0);
    scopeRow->addWidget(scope);
    scopeRow->addStretch(1);
    layout->addLayout(scopeRow);

    // counter / note (Regular 11, text/muted)
    m_counterLabel = new PDFLabel(QString(), PDFThemeFonts::Role::CaptionRegular, PDFThemeColors::TextMuted, this);
    m_counterLabel->setObjectName(QStringLiteral("editContentFindCounter"));
    m_counterLabel->setWordWrap(true);
    layout->addWidget(m_counterLabel);

    // actions: Previous, Next, Replace (primary), Replace All - 36 px, no icons
    QHBoxLayout* actions = new QHBoxLayout();
    actions->setContentsMargins(0, 0, 0, 0);
    actions->setSpacing(8);
    m_previousButton = PDFAppPageWidgets::createButton(QString(), QString(), false, this);
    m_nextButton = PDFAppPageWidgets::createButton(QString(), QString(), false, this);
    m_replaceButton = PDFAppPageWidgets::createButton(QString(), QString(), true, this);
    m_replaceAllButton = PDFAppPageWidgets::createButton(QString(), QString(), false, this);
    m_previousButton->setObjectName(QStringLiteral("editContentFindPrevious"));
    m_nextButton->setObjectName(QStringLiteral("editContentFindNext"));
    m_replaceButton->setObjectName(QStringLiteral("editContentFindReplace"));
    m_replaceAllButton->setObjectName(QStringLiteral("editContentFindReplaceAll"));
    for (QPushButton* button : { m_previousButton.data(), m_nextButton.data(), m_replaceButton.data(), m_replaceAllButton.data() })
    {
        button->setFixedHeight(36);
        button->setAutoDefault(false);
        actions->addWidget(button);
    }
    actions->addStretch(1);
    connect(m_previousButton.data(), &QPushButton::clicked, this, &PDFAppEditContentFindPanel::onPreviousClicked);
    connect(m_nextButton.data(), &QPushButton::clicked, this, &PDFAppEditContentFindPanel::onNextClicked);
    connect(m_replaceButton.data(), &QPushButton::clicked, this, &PDFAppEditContentFindPanel::onReplaceClicked);
    connect(m_replaceAllButton.data(), &QPushButton::clicked, this, &PDFAppEditContentFindPanel::onReplaceAllClicked);
    layout->addLayout(actions);

    retranslateTexts();

    // The controller and the context live longer than this part (foreign senders)
    if (PDFAppEditContentFindController* controller = m_controller.data())
    {
        PDFDeferredDeletion::connect(controller, &PDFAppEditContentFindController::changed, this, &PDFAppEditContentFindPanel::onControllerChanged);
        PDFDeferredDeletion::connect(controller, &PDFAppEditContentFindController::focusRequested, this, &PDFAppEditContentFindPanel::onFocusRequested);
    }
    if (context)
    {
        PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::editingAllowedChanged, this, &PDFAppEditContentFindPanel::onControllerChanged);
    }

    // The canvas places it; it starts hidden and follows the option of the controller
    hide();
    updateState();
}

PDFAppEditContentFindPanel::~PDFAppEditContentFindPanel() = default;

void PDFAppEditContentFindPanel::retranslateTexts()
{
    m_titleLabel->setText(tr("Find and Replace"));
    m_closeButton->setToolTip(tr("Close"));
    m_closeButton->setAccessibleName(tr("Close"));
    m_findLabel->setText(tr("Find"));
    m_replaceLabel->setText(tr("Replace with"));
    m_matchCaseChip->setText(tr("Match case"));
    m_wholeWordsChip->setText(tr("Whole words"));
    m_scopeControl->setAccessibleName(tr("Scope"));
    if (QLayout* scopeLayout = m_scopeControl->layout())
    {
        const QStringList texts = { tr("This page"), tr("All pages") };
        for (int i = 0; i < scopeLayout->count() && i < texts.size(); ++i)
        {
            if (QAbstractButton* segment = qobject_cast<QAbstractButton*>(scopeLayout->itemAt(i)->widget()))
            {
                segment->setText(texts[i]);
            }
        }
    }
    m_previousButton->setText(tr("Previous"));
    m_nextButton->setText(tr("Next"));
    m_replaceButton->setText(tr("Replace"));
    m_replaceAllButton->setText(tr("Replace All"));
    updateState();
}

void PDFAppEditContentFindPanel::updateState()
{
    PDFAppEditContentFindController* controller = m_controller.data();
    if (!controller || !m_findField)
    {
        return;
    }

    // The values of the controller (no signal of a widget back: the blockers)
    if (m_findField->text() != controller->getQuery())
    {
        m_findField->setText(controller->getQuery());
    }
    if (m_replaceField->text() != controller->getReplacement())
    {
        m_replaceField->setText(controller->getReplacement());
    }
    const PDFContentTextSearchOptions options = controller->getSearchOptions();
    {
        const QSignalBlocker matchCaseBlocker(m_matchCaseChip.data());
        const QSignalBlocker wholeWordsBlocker(m_wholeWordsChip.data());
        const QSignalBlocker scopeBlocker(m_scopeControl.data());
        m_matchCaseChip->setChecked(options.isCaseSensitive);
        m_wholeWordsChip->setChecked(options.isWholeWords);
        m_scopeControl->setCurrentIndex(controller->isAllPages() ? 1 : 0);
    }
    m_counterLabel->setText(controller->getCounterText());

    const bool hasMatch = !controller->getMatches().empty();
    const bool canMove = hasMatch || (controller->isAllPages() && controller->getDocumentCount().value_or(0) > 0);
    m_previousButton->setEnabled(canMove && !controller->isReplacing());
    m_nextButton->setEnabled(canMove && !controller->isReplacing());
    m_replaceButton->setEnabled(controller->canReplace() && controller->getCurrentIndex() >= 0);
    m_replaceAllButton->setEnabled(controller->canReplace() && (hasMatch || (controller->isAllPages() && controller->getDocumentCount().value_or(1) > 0)));

    const bool isShown = controller->isPanelVisible();
    if (isShown != isVisible())
    {
        setVisible(isShown);
    }

    // R11-18 (zadani_gui.md 4.23): a new current match is announced ("Match 2 of 5 on this page"), also when the selection
    // stays the same text object. R13-5: through the one announcement per turn of the canvas (it wins over the
    // announcement of the selection of the same turn), the match part only - not the note of the counter line
    const int currentIndex = controller->getCurrentIndex();
    const PDFContentContainerKey currentContainer = controller->getMatchesContainer();
    if (currentIndex != m_announcedIndex || !(currentContainer == m_announcedContainer))
    {
        m_announcedIndex = currentIndex;
        m_announcedContainer = currentContainer;
        PDFAppEditContentView* view = m_context ? m_context->getView() : nullptr;
        if (currentIndex >= 0 && isShown && view && !PDFDeferredDeletion::isRetired(view))
        {
            view->announce(controller->getMatchText());
        }
    }
}

void PDFAppEditContentFindPanel::onControllerChanged()
{
    updateState();
}

void PDFAppEditContentFindPanel::onFocusRequested()
{
    updateState();
    if (m_findField && isVisible())
    {
        m_findField->setFocus(Qt::ShortcutFocusReason);
        m_findField->selectAll();
    }
}

void PDFAppEditContentFindPanel::onFindEdited(const QString& text)
{
    if (m_controller)
    {
        m_controller->setQuery(text);
    }
}

void PDFAppEditContentFindPanel::onReplaceEdited(const QString& text)
{
    if (m_controller)
    {
        m_controller->setReplacement(text);
    }
}

void PDFAppEditContentFindPanel::onMatchCaseToggled(bool isChecked)
{
    if (m_controller)
    {
        m_controller->setMatchCase(isChecked);
    }
}

void PDFAppEditContentFindPanel::onWholeWordsToggled(bool isChecked)
{
    if (m_controller)
    {
        m_controller->setWholeWords(isChecked);
    }
}

void PDFAppEditContentFindPanel::onScopeChanged(int index)
{
    if (m_controller)
    {
        m_controller->setAllPages(index == 1);
    }
}

void PDFAppEditContentFindPanel::onPreviousClicked()
{
    if (m_controller)
    {
        m_controller->findPrevious();
    }
}

void PDFAppEditContentFindPanel::onNextClicked()
{
    if (m_controller)
    {
        m_controller->findNext();
    }
}

void PDFAppEditContentFindPanel::onReplaceClicked()
{
    // The commands may close the tool: the last call
    if (m_controller)
    {
        m_controller->replaceCurrent();
    }
}

void PDFAppEditContentFindPanel::onReplaceAllClicked()
{
    if (m_controller)
    {
        m_controller->replaceAll();
    }
}

void PDFAppEditContentFindPanel::onCloseClicked()
{
    // The canvas gets the focus back; the option hides this panel (the last call)
    QPointer<PDFAppEditContentFindPanel> guard(this);
    if (m_context)
    {
        if (PDFAppEditContentView* view = m_context->getView())
        {
            view->setFocus(Qt::OtherFocusReason);
        }
    }
    if (guard && m_controller)
    {
        m_controller->setPanelVisible(false);
    }
}

void PDFAppEditContentFindPanel::keyPressEvent(QKeyEvent* event)
{
    // A line edit leaves Enter and Esc to its parent
    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter)
    {
        event->accept();
        if (event->modifiers().testFlag(Qt::ShiftModifier))
        {
            onPreviousClicked();
        }
        else
        {
            onNextClicked();
        }
        return;
    }
    if (event->key() == Qt::Key_Escape)
    {
        event->accept();
        onCloseClicked();
        return;
    }
    BaseClass::keyPressEvent(event);
}

void PDFAppEditContentFindPanel::changeEvent(QEvent* event)
{
    BaseClass::changeEvent(event);
    if (event->type() == QEvent::LanguageChange && m_titleLabel)
    {
        retranslateTexts();
    }
}

}   // namespace pdf

#include "moc_pdfappeditcontentfind.cpp"
