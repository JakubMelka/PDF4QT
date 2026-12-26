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

#include "pdfappocrannouncer.h"
#include "pdfapplocale.h"
#include "pdfdeferreddeletion.h"

#include <QAccessible>
#include <QWidget>

namespace pdf
{

PDFAppOcrAnnouncer::PDFAppOcrAnnouncer(QWidget* widget) :
    BaseClass(widget),
    m_widget(widget)
{
    setObjectName(QStringLiteral("ocrAnnouncer"));
}

PDFAppOcrAnnouncer::~PDFAppOcrAnnouncer() = default;

PDFAppOcrAnnouncer* PDFAppOcrAnnouncer::get(QWidget* widget)
{
    if (!widget)
    {
        return nullptr;
    }

    PDFAppOcrAnnouncer* announcer = widget->findChild<PDFAppOcrAnnouncer*>(QString(), Qt::FindDirectChildrenOnly);
    return announcer ? announcer : new PDFAppOcrAnnouncer(widget);
}

void PDFAppOcrAnnouncer::announce(const QString& text)
{
#if QT_CONFIG(accessibility)
    if (text.isEmpty() || !QAccessible::isActive() || !m_widget || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    m_texts.removeAll(text);
    m_texts.append(text);
    while (m_texts.size() > MAXIMUM_TEXTS)
    {
        m_texts.removeFirst();
    }

    if (!m_isTurnQueued)
    {
        m_isTurnQueued = true;
        QMetaObject::invokeMethod(this, &PDFAppOcrAnnouncer::onTurn, Qt::QueuedConnection);
    }
#else
    Q_UNUSED(text);
#endif
}

void PDFAppOcrAnnouncer::announceProgress(const QString& name, qint64 done, qint64 total)
{
    if (total <= 0 || done <= 0 || done >= total)
    {
        return;
    }

    const int percent = int(double(done) / double(total) * 100.0);
    const int step = percent / PROGRESS_STEP;
    if (step <= m_progressStep)
    {
        return;
    }

    m_progressStep = step;
    announce(tr("%1: %2 % done").arg(name, PDFAppLocale::formatNumber(step * PROGRESS_STEP)));
}

bool PDFAppOcrAnnouncer::isWorkWanted() const
{
    return QAccessible::isActive() || m_isWorking;
}

void PDFAppOcrAnnouncer::updateWork(const Work& work)
{
    if (!QAccessible::isActive())
    {
        m_isWorking = false;
        return;
    }

    if (work.isRunning && !m_isWorking)
    {
        m_isWorking = true;
        m_isStopTold = false;
        resetProgress();
        announce(work.startText);
    }
    else if (!work.isRunning && m_isWorking)
    {
        m_isWorking = false;
        announce(work.endText);
        return;
    }

    if (!work.isRunning)
    {
        return;
    }
    if (!work.isStopping)
    {
        announceProgress(work.name, work.done, work.total);
    }
    else if (!m_isStopTold)
    {
        m_isStopTold = true;
        announce(work.stopText);
    }
}

void PDFAppOcrAnnouncer::onTurn()
{
    m_isTurnQueued = false;
    const QString text = m_texts.join(QLatin1Char(' '));
    m_texts.clear();

#if QT_CONFIG(accessibility) && QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    QWidget* widget = m_widget.data();
    if (text.isEmpty() || !widget || !QAccessible::isActive() || PDFDeferredDeletion::isRetired(widget))
    {
        return;
    }

    m_lastText = text;
    ++m_eventCount;

    // The last call: polite is the default of the event
    QAccessibleAnnouncementEvent event(widget, text);
    QAccessible::updateAccessibility(&event);
#endif
}

}   // namespace pdf

#include "moc_pdfappocrannouncer.cpp"
