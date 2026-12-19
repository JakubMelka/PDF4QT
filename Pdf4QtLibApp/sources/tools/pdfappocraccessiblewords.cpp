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

/// The accessible interface of one word (see the holder): it holds the holder by QPointer and its identity only
class PDFAppOcrAccessibleWord : public QAccessibleInterface
{
public:
    explicit PDFAppOcrAccessibleWord(PDFAppOcrAccessibleWords* holder, PDFInteger pageIndex, quint64 revision, int wordId) :
        m_holder(holder),
        m_pageIndex(pageIndex),
        m_revision(revision),
        m_wordId(wordId)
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
                return m_holder->getWordObject(index).name;
            case QAccessible::Description:
                return m_holder->getWordObject(index).description;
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
        return index >= 0 ? getScreenRect(m_holder->getWordObject(index)) : QRect();
    }

    virtual QAccessible::Role role() const override
    {
        return QAccessible::StaticText;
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

        const PDFAppOcrAccessibleObject object = m_holder->getWordObject(index);
        const PDFAppOcrCanvasView* view = m_holder->getView();
        const QRect screenRect = getScreenRect(object);
        state.focusable = true;
        state.selectable = true;
        state.selected = object.isSelected;
        state.focused = object.isSelected && view->hasFocus();
        state.editable = object.isEditable;
        state.readOnly = !object.isEditable;
        state.invisible = !view->isVisible();
        state.offscreen = !view->isVisible() || screenRect.isEmpty() || !screenRect.intersects(getVisibleScreenRect(view));
        return state;
    }

    PDFAppOcrAccessibleWords* getHolder() const { return m_holder.data(); }

    /// The index of the word in the list of now (-1 = the interface is not valid)
    int getIndex() const
    {
        const PDFAppOcrAccessibleWords* holder = m_holder.data();
        return holder && holder->isLive() ? holder->getWordIndex(m_pageIndex, m_revision, m_wordId) : -1;
    }

    /// The box of the word on the screen: the page space mapped by the leading pane of the canvas, each edge rounded,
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
    int m_wordId = 0;
};

/// The accessible interface of the view of the canvas: Qt's interface of the widget with the words first
class PDFAppOcrAccessibleCanvas : public QAccessibleWidgetV2
{
public:
    explicit PDFAppOcrAccessibleCanvas(PDFAppOcrCanvasView* view) :
        QAccessibleWidgetV2(view, QAccessible::Client)
    {

    }

    virtual int childCount() const override
    {
        const PDFAppOcrAccessibleWords* holder = getHolder();
        return (holder ? holder->getWordCount() : 0) + QAccessibleWidgetV2::childCount();
    }

    virtual QAccessibleInterface* child(int index) const override
    {
        PDFAppOcrAccessibleWords* holder = getHolder();
        const int wordCount = holder ? holder->getWordCount() : 0;
        if (index >= 0 && index < wordCount)
        {
            return holder->getChild(index);
        }
        return index >= wordCount ? QAccessibleWidgetV2::child(index - wordCount) : nullptr;
    }

    virtual int indexOfChild(const QAccessibleInterface* child) const override
    {
        PDFAppOcrAccessibleWords* holder = getHolder();
        const int wordCount = holder ? holder->getWordCount() : 0;
        if (const PDFAppOcrAccessibleWord* word = dynamic_cast<const PDFAppOcrAccessibleWord*>(child))
        {
            return holder && word->getHolder() == holder ? word->getIndex() : -1;
        }

        const int widgetIndex = child ? QAccessibleWidgetV2::indexOfChild(child) : -1;
        return widgetIndex >= 0 ? wordCount + widgetIndex : -1;
    }

    virtual QAccessibleInterface* childAt(int x, int y) const override
    {
        // A child widget (the popup) on top; then the word under the point (the first in the reading order)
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
        const int count = holder->getWordCount();
        for (int index = 0; index < count; ++index)
        {
            if (holder->getWordObject(index).pageRect.contains(pagePoint))
            {
                return holder->getChild(index);
            }
        }
        return nullptr;
    }

    virtual QAccessibleInterface* focusChild() const override
    {
        PDFAppOcrAccessibleWords* holder = getHolder();
        const PDFAppOcrCanvasView* view = holder ? holder->getView() : nullptr;
        const int index = view && view->hasFocus() ? holder->getCurrentWordIndex() : -1;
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
    /// The holder of the view while the canvas is live; nullptr otherwise (no word is a child then)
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
    // The canvas is not live from the first statement; then every interface of a word goes (none outlives the canvas)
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

int PDFAppOcrAccessibleWords::getWordCount() const
{
    // The objects of the source but the page itself (the object 0), bounded by MAXIMUM_OBJECTS
    const PDFInteger pageIndex = getPageIndex();
    return pageIndex >= 0 ? qMax(0, m_part->getObjectCount(pageIndex) - 1) : 0;
}

PDFAppOcrAccessibleObject PDFAppOcrAccessibleWords::getWordObject(int index) const
{
    const PDFInteger pageIndex = getPageIndex();
    return pageIndex >= 0 && index >= 0 ? m_part->getObject(pageIndex, index + 1) : PDFAppOcrAccessibleObject();
}

void PDFAppOcrAccessibleWords::updateIndex() const
{
    // Once per list: the ids of the words of the shown page (bounded by the source)
    const PDFInteger pageIndex = getPageIndex();
    const quint64 revision = getRevision();
    const quint64 version = pageIndex >= 0 ? m_part->getWordPlacesVersion() : 0;
    if (m_isIndexValid && pageIndex == m_indexPage && revision == m_indexRevision && version == m_indexVersion)
    {
        return;
    }

    m_indexOfWord.clear();
    const int count = getWordCount();
    for (int index = 0; index < count; ++index)
    {
        m_indexOfWord.emplace(m_part->getWordId(index), index);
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

int PDFAppOcrAccessibleWords::getCurrentWordIndex() const
{
    const PDFOCRReviewCursor* cursor = isLive() ? m_part->getReviewCursor() : nullptr;
    const PDFOCRReviewWord current = cursor ? cursor->getCurrentWord() : PDFOCRReviewWord();
    return current.isValid() ? getWordIndex(current.pageIndex, getRevision(), current.wordId) : -1;
}

QAccessibleInterface* PDFAppOcrAccessibleWords::getChild(int index)
{
#if QT_CONFIG(accessibility)
    if (!isLive() || index < 0 || index >= getWordCount())
    {
        return nullptr;
    }

    const Identity identity{ getPageIndex(), getRevision(), m_part->getWordId(index) };
    const auto it = m_records.find(identity);
    if (it != m_records.cend())
    {
        if (QAccessibleInterface* accessible = QAccessible::accessibleInterface(it->second))
        {
            return accessible;
        }
    }

    // Created at the first question and registered: the cache of Qt owns it from now on
    QAccessibleInterface* accessible = new PDFAppOcrAccessibleWord(this, identity.pageIndex, identity.revision, identity.wordId);
    m_records[identity] = QAccessible::registerAccessibleInterface(accessible);
    ++m_createdInterfaceCount;
    return accessible;
#else
    Q_UNUSED(index);
    return nullptr;
#endif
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
    m_isListChanged = false;
    m_isCurrentWordChanged = false;
    if (!isLive())
    {
        return;
    }

#if QT_CONFIG(accessibility)
    // The events only while a client listens: ONE reorder of the list, ONE focus of the current word
    QPointer<PDFAppOcrAccessibleWords> self(this);
    if (QAccessible::isActive())
    {
        if (isListChanged)
        {
            QAccessibleEvent event(m_view.data(), QAccessible::ObjectReorder);
            ++m_reorderEventCount;
            QAccessible::updateAccessibility(&event);
        }

        const int currentIndex = self && isLive() && m_view->hasFocus() ? getCurrentWordIndex() : -1;
        if (isCurrentWordChanged && currentIndex >= 0)
        {
            if (QAccessibleInterface* child = getChild(currentIndex))
            {
                QAccessibleEvent event(child, QAccessible::Focus);
                ++m_focusEventCount;
                QAccessible::updateAccessibility(&event);
            }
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
#endif
}

void PDFAppOcrAccessibleWords::deleteDeadInterfaces(bool isAll)
{
#if QT_CONFIG(accessibility)
    // The identities first, then the deletions (a handler of ObjectDestroyed may read the holder)
    std::vector<unsigned int> dead;
    for (auto it = m_records.begin(); it != m_records.end();)
    {
        if (isAll || getWordIndex(it->first.pageIndex, it->first.revision, it->first.wordId) < 0)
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
