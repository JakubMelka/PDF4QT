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

#include "pdfappocraccessiblewords.h"
#include "pdfappocrcanvas.h"
#include "pdfappocrregions.h"
#include "pdfappocrworkspace.h"
#include "pdfdeferreddeletion.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrreviewcursor.h"

#include <QAccessible>
#include <QAccessibleWidget>
#include <QCoreApplication>
#include <QWidget>
#include <QWindow>

#include <cmath>

namespace pdf
{

#if QT_CONFIG(accessibility)

/// The accessible interface of one word or one region (see the holder): it holds the holder by QPointer and its identity
/// only. A region has the action Press, which selects it (R12b-5; from the event loop)
class PDFAppOcrAccessibleWord : public QAccessibleInterface, public QAccessibleActionInterface
{
public:
    explicit PDFAppOcrAccessibleWord(PDFAppOcrAccessibleWords* holder, PDFInteger pageIndex, quint64 revision, int id, bool isRegion) :
        m_holder(holder),
        m_pageIndex(pageIndex),
        m_revision(revision),
        m_id(id),
        m_isRegion(isRegion)
    {

    }

    virtual bool isValid() const override
    {
        return getIndex() >= 0;
    }

    virtual QObject* object() const override
    {
        return nullptr;
    }

    virtual QWindow* window() const override
    {
        const PDFAppOcrCanvasView* view = isValid() ? m_holder->getView() : nullptr;
        return view && view->window() ? view->window()->windowHandle() : nullptr;
    }

    virtual QAccessibleInterface* parent() const override
    {
        PDFAppOcrCanvasView* view = isValid() ? m_holder->getView() : nullptr;
        return view ? QAccessible::queryAccessibleInterface(view) : nullptr;
    }

    virtual QAccessibleInterface* child(int index) const override
    {
        Q_UNUSED(index);
        return nullptr;
    }

    virtual int childCount() const override
    {
        return 0;
    }

    virtual int indexOfChild(const QAccessibleInterface* child) const override
    {
        Q_UNUSED(child);
        return -1;
    }

    virtual QAccessibleInterface* childAt(int x, int y) const override
    {
        Q_UNUSED(x);
        Q_UNUSED(y);
        return nullptr;
    }

    virtual QString text(QAccessible::Text type) const override
    {
        const int index = getIndex();
        if (index < 0)
        {
            return QString();
        }

        switch (type)
        {
            case QAccessible::Name:
                return getObject(index).name;
            case QAccessible::Description:
                return getObject(index).description;
            default:
                break;
        }
        return QString();
    }

    virtual void setText(QAccessible::Text type, const QString& text) override
    {
        Q_UNUSED(type);
        Q_UNUSED(text);
    }

    virtual QRect rect() const override
    {
        const int index = getIndex();
        return index >= 0 ? getScreenRect(getObject(index)) : QRect();
    }

    virtual QAccessible::Role role() const override
    {
        return m_isRegion ? QAccessible::Grouping : QAccessible::StaticText;
    }

    virtual QAccessible::State state() const override
    {
        QAccessible::State state;
        const int index = getIndex();
        if (index < 0)
        {
            state.invalid = true;
            return state;
        }

        const PDFAppOcrAccessibleObject object = getObject(index);
        const PDFAppOcrCanvasView* view = m_holder->getView();
        const QRect screenRect = getScreenRect(object);
        state.focusable = true;
        state.selectable = true;
        state.selected = object.isSelected;
        state.focused = object.isSelected && view->hasFocus();
        state.editable = !m_isRegion && object.isEditable;
        state.readOnly = !object.isEditable;
        state.invisible = !view->isVisible();
        state.offscreen = !view->isVisible() || screenRect.isEmpty() || !screenRect.intersects(getVisibleScreenRect(view));
        return state;
    }

    virtual void* interface_cast(QAccessible::InterfaceType type) override
    {
        if (type == QAccessible::ActionInterface && m_isRegion)
        {
            return static_cast<QAccessibleActionInterface*>(this);
        }
        return nullptr;
    }

    virtual QStringList actionNames() const override
    {
        return m_isRegion && getIndex() >= 0 ? QStringList(pressAction()) : QStringList();
    }

    virtual QString localizedActionDescription(const QString& actionName) const override
    {
        return actionName == pressAction() ? QCoreApplication::translate("pdf::PDFAppOcrAccessibleWords", "Selects the region") : QString();
    }

    virtual void doAction(const QString& actionName) override
    {
        // The selection is queued by the regions part (a screen reader may call at any time)
        PDFAppOcrCanvasPart* part = m_holder ? m_holder->getPart() : nullptr;
        PDFAppOcrCanvasRegions* regions = part ? PDFAppOcrCanvasRegions::get(part->getWorkspace()) : nullptr;
        if (m_isRegion && actionName == pressAction() && getIndex() >= 0 && regions)
        {
            regions->requestSelection(m_pageIndex, m_id);
        }
    }

    virtual QStringList keyBindingsForAction(const QString& actionName) const override
    {
        Q_UNUSED(actionName);
        return QStringList();
    }

    PDFAppOcrAccessibleWords* getHolder() const { return m_holder.data(); }
    bool isRegion() const { return m_isRegion; }

    /// The index of the object in the list of now (-1 = the interface is not valid)
    int getIndex() const
    {
        const PDFAppOcrAccessibleWords* holder = m_holder.data();
        if (!holder || !holder->isLive())
        {
            return -1;
        }
        return m_isRegion ? holder->getRegionIndex(m_pageIndex, m_revision, m_id) : holder->getWordIndex(m_pageIndex, m_revision, m_id);
    }

    /// The object of the source of the index
    PDFAppOcrAccessibleObject getObject(int index) const
    {
        return m_isRegion ? m_holder->getRegionObject(index) : m_holder->getWordObject(index);
    }

    /// The box of the object on the screen: the page space mapped by the leading pane of the canvas, each edge rounded,
    /// at least one pixel wide and high, moved by the position of the view on the screen
    QRect getScreenRect(const PDFAppOcrAccessibleObject& object) const
    {
        const PDFAppOcrCanvasPart* part = m_holder ? m_holder->getPart() : nullptr;
        const PDFAppOcrCanvasView* view = m_holder ? m_holder->getView() : nullptr;
        const std::optional<QTransform> pageToView = part ? part->getLeadingPageToView() : std::nullopt;
        if (!view || !pageToView || object.pageRect.isEmpty())
        {
            return QRect();
        }

        const QRectF viewRect = pageToView->mapRect(object.pageRect);
        const int left = qRound(viewRect.left());
        const int top = qRound(viewRect.top());
        const int right = qMax(left + 1, int(qRound(viewRect.right())));
        const int bottom = qMax(top + 1, int(qRound(viewRect.bottom())));
        return QRect(QPoint(left, top), QPoint(right - 1, bottom - 1)).translated(view->mapToGlobal(QPoint(0, 0)));
    }

    /// The part of the view inside of the viewport on the screen
    QRect getVisibleScreenRect(const PDFAppOcrCanvasView* view) const
    {
        const PDFAppOcrCanvasPart* part = m_holder ? m_holder->getPart() : nullptr;
        const QRect visible = part ? part->getVisibleViewRect() : QRect();
        return visible.translated(view->mapToGlobal(QPoint(0, 0)));
    }

private:
    QPointer<PDFAppOcrAccessibleWords> m_holder;
    PDFInteger m_pageIndex = -1;
    quint64 m_revision = 0;
    int m_id = 0;
    bool m_isRegion = false;
};

/// The accessible interface of the view of the canvas: Qt's interface of the widget with the regions and the words first
class PDFAppOcrAccessibleCanvas : public QAccessibleWidgetV2
{
public:
    explicit PDFAppOcrAccessibleCanvas(PDFAppOcrCanvasView* view) :
        QAccessibleWidgetV2(view, QAccessible::Grouping)
    {

    }

    /// The description of the widget (what is shown) with the keys of the canvas
    virtual QString text(QAccessible::Text type) const override
    {
        const QString text = QAccessibleWidgetV2::text(type);
        const PDFAppOcrAccessibleWords* holder = type == QAccessible::Description ? getHolder() : nullptr;
        const PDFAppOcrCanvasPart* part = holder ? holder->getPart() : nullptr;
        const QString keys = part && part->getShownPage() >= 0 ? part->getKeysText() : QString();
        return keys.isEmpty() ? text : (text.isEmpty() ? keys : PDFAppOcrAccessibleWords::tr("%1. %2").arg(text, keys));
    }

    virtual int childCount() const override
    {
        const PDFAppOcrAccessibleWords* holder = getHolder();
        return (holder ? holder->getRegionCount() + holder->getWordCount() : 0) + QAccessibleWidgetV2::childCount();
    }

    virtual QAccessibleInterface* child(int index) const override
    {
        PDFAppOcrAccessibleWords* holder = getHolder();
        const int regionCount = holder ? holder->getRegionCount() : 0;
        const int wordCount = holder ? holder->getWordCount() : 0;
        if (index >= 0 && index < regionCount)
        {
            return holder->getRegionChild(index);
        }
        if (index >= regionCount && index < regionCount + wordCount)
        {
            return holder->getChild(index - regionCount);
        }
        return index >= regionCount + wordCount ? QAccessibleWidgetV2::child(index - regionCount - wordCount) : nullptr;
    }

    virtual int indexOfChild(const QAccessibleInterface* child) const override
    {
        PDFAppOcrAccessibleWords* holder = getHolder();
        const int regionCount = holder ? holder->getRegionCount() : 0;
        const int wordCount = holder ? holder->getWordCount() : 0;
        if (const PDFAppOcrAccessibleWord* item = dynamic_cast<const PDFAppOcrAccessibleWord*>(child))
        {
            if (!holder || item->getHolder() != holder)
            {
                return -1;
            }
            const int index = item->getIndex();
            return index < 0 ? -1 : (item->isRegion() ? index : regionCount + index);
        }

        const int widgetIndex = child ? QAccessibleWidgetV2::indexOfChild(child) : -1;
        return widgetIndex >= 0 ? regionCount + wordCount + widgetIndex : -1;
    }

    virtual QAccessibleInterface* childAt(int x, int y) const override
    {
        // A child widget (the popup) on top; then the word under the point (the first in the reading order), then the
        // smallest region
        if (QAccessibleInterface* widgetChild = QAccessibleWidgetV2::childAt(x, y))
        {
            return widgetChild;
        }

        PDFAppOcrAccessibleWords* holder = getHolder();
        const PDFAppOcrCanvasPart* part = holder ? holder->getPart() : nullptr;
        const PDFAppOcrCanvasView* view = holder ? holder->getView() : nullptr;
        const std::optional<QTransform> pageToView = part ? part->getLeadingPageToView() : std::nullopt;
        if (!view || !pageToView || !pageToView->isInvertible() || !view->isVisible())
        {
            return nullptr;
        }

        const QPointF pagePoint = pageToView->inverted().map(QPointF(view->mapFromGlobal(QPoint(x, y))));
        const int wordCount = holder->getWordCount();
        for (int index = 0; index < wordCount; ++index)
        {
            if (holder->getWordObject(index).pageRect.contains(pagePoint))
            {
                return holder->getChild(index);
            }
        }

        int bestIndex = -1;
        qreal bestArea = 0.0;
        const int regionCount = holder->getRegionCount();
        for (int index = 0; index < regionCount; ++index)
        {
            const QRectF rect = holder->getRegionObject(index).pageRect;
            const qreal area = rect.width() * rect.height();
            if (rect.contains(pagePoint) && (bestIndex < 0 || area < bestArea))
            {
                bestIndex = index;
                bestArea = area;
            }
        }
        return bestIndex >= 0 ? holder->getRegionChild(bestIndex) : nullptr;
    }

    virtual QAccessibleInterface* focusChild() const override
    {
        // The selected region, else the current word of the review, while the view has the focus
        PDFAppOcrAccessibleWords* holder = getHolder();
        const PDFAppOcrCanvasView* view = holder ? holder->getView() : nullptr;
        const bool hasFocus = view && view->hasFocus();
        const int regionIndex = hasFocus ? holder->getSelectedRegionIndex() : -1;
        if (regionIndex >= 0)
        {
            return holder->getRegionChild(regionIndex);
        }
        const int index = hasFocus ? holder->getCurrentWordIndex() : -1;
        return index >= 0 ? holder->getChild(index) : QAccessibleWidgetV2::focusChild();
    }

    /// The factory of the interface (QAccessible::installFactory)
    static QAccessibleInterface* create(const QString& className, QObject* object)
    {
        if (className != QLatin1String(PDFAppOcrCanvasView::staticMetaObject.className()))
        {
            return nullptr;
        }

        // A view inside of the constructor or the destructor of a base class is no view yet / any more
        PDFAppOcrCanvasView* view = qobject_cast<PDFAppOcrCanvasView*>(object);
        return view ? new PDFAppOcrAccessibleCanvas(view) : nullptr;
    }

private:
    /// The holder of the view while the canvas is live; nullptr otherwise (no object is a child then)
    PDFAppOcrAccessibleWords* getHolder() const
    {
        PDFAppOcrAccessibleWords* holder = PDFAppOcrAccessibleWords::get(object());
        return holder && holder->isLive() ? holder : nullptr;
    }
};

/// The registration of the factory: installed once, removed when the library is unloaded while the application runs
class PDFAppOcrAccessibleWordsRegistration
{
public:
    PDFAppOcrAccessibleWordsRegistration()
    {
        QAccessible::installFactory(&PDFAppOcrAccessibleCanvas::create);
    }

    ~PDFAppOcrAccessibleWordsRegistration()
    {
        if (QCoreApplication::instance())
        {
            QAccessible::removeFactory(&PDFAppOcrAccessibleCanvas::create);
        }
    }

    PDFAppOcrAccessibleWordsRegistration(const PDFAppOcrAccessibleWordsRegistration&) = delete;
    PDFAppOcrAccessibleWordsRegistration& operator=(const PDFAppOcrAccessibleWordsRegistration&) = delete;
};

#endif  // QT_CONFIG(accessibility)

PDFAppOcrAccessibleWords::PDFAppOcrAccessibleWords(PDFAppOcrCanvasPart* part, PDFAppOcrCanvasView* view) :
    BaseClass(view),
    m_part(part),
    m_view(view)
{
    setObjectName(QStringLiteral("ocrAccessibleWords"));
}

PDFAppOcrAccessibleWords::~PDFAppOcrAccessibleWords()
{
    // The canvas is not live from the first statement; then every interface of an object goes (none outlives the canvas)
    m_isDestroying = true;
    deleteDeadInterfaces(true);
}

void PDFAppOcrAccessibleWords::installFactory()
{
#if QT_CONFIG(accessibility)
    static PDFAppOcrAccessibleWordsRegistration registration;
    Q_UNUSED(registration);
#endif
}

PDFAppOcrAccessibleWords* PDFAppOcrAccessibleWords::get(const QObject* view)
{
    return view ? view->findChild<PDFAppOcrAccessibleWords*>(QStringLiteral("ocrAccessibleWords"), Qt::FindDirectChildrenOnly) : nullptr;
}

bool PDFAppOcrAccessibleWords::isLive() const
{
    const PDFAppOcrCanvasPart* part = m_part.data();
    return !m_isDestroying && part && m_view && !PDFDeferredDeletion::isRetired(part) && !PDFDeferredDeletion::isRetired(m_view.data()) &&
           part->getWorkspace() && !part->getWorkspace()->isShutDown();
}

PDFInteger PDFAppOcrAccessibleWords::getPageIndex() const
{
    return isLive() ? m_part->getShownPage() : -1;
}

quint64 PDFAppOcrAccessibleWords::getRevision() const
{
    const PDFOCRDocumentState* state = isLive() ? m_part->getWorkspace()->getState() : nullptr;
    return state ? state->getRevision() : 0;
}

int PDFAppOcrAccessibleWords::getRegionCount() const
{
    // The objects 1 .. n of the source (stage O4), bounded by MAXIMUM_OBJECTS
    const PDFInteger pageIndex = getPageIndex();
    return pageIndex >= 0 ? m_part->getRegionObjectCount() : 0;
}

int PDFAppOcrAccessibleWords::getWordCount() const
{
    // The objects of the source but the page itself (the object 0) and the regions, bounded by MAXIMUM_OBJECTS
    const PDFInteger pageIndex = getPageIndex();
    return pageIndex >= 0 ? qMax(0, m_part->getObjectCount(pageIndex) - 1 - m_part->getRegionObjectCount()) : 0;
}

PDFAppOcrAccessibleObject PDFAppOcrAccessibleWords::getWordObject(int index) const
{
    const PDFInteger pageIndex = getPageIndex();
    return pageIndex >= 0 && index >= 0 ? m_part->getObject(pageIndex, index + 1 + m_part->getRegionObjectCount()) : PDFAppOcrAccessibleObject();
}

PDFAppOcrAccessibleObject PDFAppOcrAccessibleWords::getRegionObject(int index) const
{
    const PDFInteger pageIndex = getPageIndex();
    return pageIndex >= 0 && index >= 0 && index < m_part->getRegionObjectCount() ? m_part->getObject(pageIndex, index + 1) : PDFAppOcrAccessibleObject();
}

void PDFAppOcrAccessibleWords::updateIndex() const
{
    // Once per list: the ids of the regions and of the words of the shown page (bounded by the source)
    const PDFInteger pageIndex = getPageIndex();
    const quint64 revision = getRevision();
    const quint64 version = pageIndex >= 0 ? m_part->getWordPlacesVersion() : 0;
    if (m_isIndexValid && pageIndex == m_indexPage && revision == m_indexRevision && version == m_indexVersion)
    {
        return;
    }

    m_indexOfWord.clear();
    m_indexOfRegion.clear();
    const int count = getWordCount();
    for (int index = 0; index < count; ++index)
    {
        m_indexOfWord.emplace(m_part->getWordId(index), index);
    }
    const int regionCount = getRegionCount();
    for (int index = 0; index < regionCount; ++index)
    {
        m_indexOfRegion.emplace(m_part->getRegionId(index), index);
    }
    m_indexPage = pageIndex;
    m_indexRevision = revision;
    m_indexVersion = m_part && pageIndex >= 0 ? m_part->getWordPlacesVersion() : 0;
    m_isIndexValid = true;
}

int PDFAppOcrAccessibleWords::getWordIndex(PDFInteger pageIndex, quint64 revision, int wordId) const
{
    if (!isLive() || pageIndex < 0 || pageIndex != getPageIndex() || revision != getRevision())
    {
        return -1;
    }

    updateIndex();
    const auto it = m_indexOfWord.find(wordId);
    return it != m_indexOfWord.cend() ? it->second : -1;
}

int PDFAppOcrAccessibleWords::getRegionIndex(PDFInteger pageIndex, quint64 revision, int regionId) const
{
    if (!isLive() || pageIndex < 0 || pageIndex != getPageIndex() || revision != getRevision())
    {
        return -1;
    }

    updateIndex();
    const auto it = m_indexOfRegion.find(regionId);
    return it != m_indexOfRegion.cend() ? it->second : -1;
}

int PDFAppOcrAccessibleWords::getCurrentWordIndex() const
{
    const PDFOCRReviewCursor* cursor = isLive() ? m_part->getReviewCursor() : nullptr;
    const PDFOCRReviewWord current = cursor ? cursor->getCurrentWord() : PDFOCRReviewWord();
    return current.isValid() ? getWordIndex(current.pageIndex, getRevision(), current.wordId) : -1;
}

int PDFAppOcrAccessibleWords::getSelectedRegionIndex() const
{
    const int regionId = isLive() ? m_part->getSelectedRegionId() : 0;
    return regionId > 0 ? getRegionIndex(getPageIndex(), getRevision(), regionId) : -1;
}

QAccessibleInterface* PDFAppOcrAccessibleWords::getInterface(const Identity& identity)
{
#if QT_CONFIG(accessibility)
    const auto it = m_records.find(identity);
    if (it != m_records.cend())
    {
        if (QAccessibleInterface* accessible = QAccessible::accessibleInterface(it->second))
        {
            return accessible;
        }
    }

    // Created at the first question and registered: the cache of Qt owns it from now on
    QAccessibleInterface* accessible = new PDFAppOcrAccessibleWord(this, identity.pageIndex, identity.revision, identity.wordId, identity.isRegion);
    m_records[identity] = QAccessible::registerAccessibleInterface(accessible);
    ++m_createdInterfaceCount;
    return accessible;
#else
    Q_UNUSED(identity);
    return nullptr;
#endif
}

QAccessibleInterface* PDFAppOcrAccessibleWords::getChild(int index)
{
    if (!isLive() || index < 0 || index >= getWordCount())
    {
        return nullptr;
    }
    return getInterface(Identity{ getPageIndex(), getRevision(), m_part->getWordId(index), false });
}

QAccessibleInterface* PDFAppOcrAccessibleWords::getRegionChild(int index)
{
    if (!isLive() || index < 0 || index >= getRegionCount())
    {
        return nullptr;
    }
    return getInterface(Identity{ getPageIndex(), getRevision(), m_part->getRegionId(index), true });
}

void PDFAppOcrAccessibleWords::listChanged()
{
    m_isListChanged = true;
    m_isIndexValid = false;
    queueTurn();
}

void PDFAppOcrAccessibleWords::currentWordChanged()
{
    m_isCurrentWordChanged = true;
    queueTurn();
}

void PDFAppOcrAccessibleWords::regionSelectionChanged()
{
    m_isRegionSelectionChanged = true;
    queueTurn();
}

void PDFAppOcrAccessibleWords::queueTurn()
{
    if (m_isTurnQueued || m_isDestroying)
    {
        return;
    }

    // Nothing is sent inside of a slot of the canvas: one turn from the event loop (the holder is the context object)
    m_isTurnQueued = true;
    QMetaObject::invokeMethod(this, &PDFAppOcrAccessibleWords::onTurn, Qt::QueuedConnection);
}

void PDFAppOcrAccessibleWords::onTurn()
{
    m_isTurnQueued = false;
    const bool isListChanged = m_isListChanged;
    const bool isCurrentWordChanged = m_isCurrentWordChanged;
    const bool isRegionSelectionChanged = m_isRegionSelectionChanged;
    m_isListChanged = false;
    m_isCurrentWordChanged = false;
    m_isRegionSelectionChanged = false;
    if (!isLive())
    {
        return;
    }

#if QT_CONFIG(accessibility)
    // The events only while a client listens: ONE reorder of the list, ONE focus of the selected region or of the
    // current word
    QPointer<PDFAppOcrAccessibleWords> self(this);
    if (QAccessible::isActive())
    {
        if (isListChanged)
        {
            QAccessibleEvent event(m_view.data(), QAccessible::ObjectReorder);
            ++m_reorderEventCount;
            QAccessible::updateAccessibility(&event);
        }

        const bool hasFocus = self && isLive() && m_view->hasFocus();
        const int regionIndex = hasFocus ? getSelectedRegionIndex() : -1;
        const int currentIndex = hasFocus ? getCurrentWordIndex() : -1;
        QAccessibleInterface* child = nullptr;
        if (isRegionSelectionChanged && regionIndex >= 0)
        {
            child = getRegionChild(regionIndex);
        }
        else if (isCurrentWordChanged && currentIndex >= 0 && regionIndex < 0)
        {
            child = getChild(currentIndex);
        }
        if (child)
        {
            QAccessibleEvent event(child, QAccessible::Focus);
            ++m_focusEventCount;
            QAccessible::updateAccessibility(&event);
        }
    }

    // A handler of an event may have closed the canvas
    if (self)
    {
        deleteDeadInterfaces(false);
    }
#else
    Q_UNUSED(isListChanged);
    Q_UNUSED(isCurrentWordChanged);
    Q_UNUSED(isRegionSelectionChanged);
#endif
}

void PDFAppOcrAccessibleWords::deleteDeadInterfaces(bool isAll)
{
#if QT_CONFIG(accessibility)
    // The identities first, then the deletions (a handler of ObjectDestroyed may read the holder)
    std::vector<unsigned int> dead;
    for (auto it = m_records.begin(); it != m_records.end();)
    {
        const Identity& identity = it->first;
        const int index = isAll ? -1 : (identity.isRegion ? getRegionIndex(identity.pageIndex, identity.revision, identity.wordId)
                                                          : getWordIndex(identity.pageIndex, identity.revision, identity.wordId));
        if (index < 0)
        {
            dead.push_back(it->second);
            it = m_records.erase(it);
        }
        else
        {
            ++it;
        }
    }
    for (const unsigned int id : dead)
    {
        if (QAccessible::accessibleInterface(id))
        {
            QAccessible::deleteAccessibleInterface(id);
        }
    }
#else
    Q_UNUSED(isAll);
#endif
}

}   // namespace pdf

#include "moc_pdfappocraccessiblewords.cpp"
