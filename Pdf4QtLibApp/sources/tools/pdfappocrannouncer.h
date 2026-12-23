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

#ifndef PDFAPPOCRANNOUNCER_H
#define PDFAPPOCRANNOUNCER_H

#include "pdfappglobal.h"

#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>

class QWidget;

namespace pdf
{

/// THE POLITE ANNOUNCEMENTS of the three tools of the recognition and of the language manager (stage O7): what
/// happens without the focus moving (a run starts, goes on, ends, is stopped; the phases of a region drawn by the
/// keyboard) is told to a screen reader by ONE QAccessibleAnnouncementEvent of a widget.
///
///  - Nothing is kept and no event is built while QAccessible::isActive() is false.
///  - The event is sent from the event loop, one per turn, never inside of the slot that asked: the texts of a turn
///    are joined in their order, a text said twice in a turn is told once, at most MAXIMUM_TEXTS of them (the last
///    ones). A widget that is closed or retired meanwhile says nothing.
///  - A progress is told at most every PROGRESS_STEP percent (announceProgress), never per page or file.
///
/// A child of its widget; it holds no object of the document. The event is the last call of its slot: a client may
/// close the widget in it. GUI thread.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrAnnouncer : public QObject
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    explicit PDFAppOcrAnnouncer(QWidget* widget);
    virtual ~PDFAppOcrAnnouncer() override;

    /// The texts of one turn at most
    static constexpr int MAXIMUM_TEXTS = 4;

    /// The step of a told progress in percent
    static constexpr int PROGRESS_STEP = 10;

    /// The announcer of the widget (made at the first question; nullptr without a widget)
    static PDFAppOcrAnnouncer* get(QWidget* widget);

    /// Queues a plain text (an empty one says nothing)
    void announce(const QString& text);

    /// "Recognition: 40 % done" - told when the work passes the next step of PROGRESS_STEP percent; the start (0 %)
    /// and the end (100 %) have texts of their own. \p name is the work ("Recognition")
    void announceProgress(const QString& name, qint64 done, qint64 total);

    /// A new work starts: its progress is told from the first step again
    void resetProgress() { m_progressStep = 0; }

    /// What a surface knows about its work whenever its state changes (a recognition, a batch, a detection, the
    /// downloads of models)
    struct Work
    {
        bool isRunning = false;
        bool isStopping = false;
        qint64 done = 0;
        qint64 total = 0;       ///< 0 = not known
        QString name;           ///< "Recognition" of "Recognition: 40 % done"
        QString startText;
        QString stopText;       ///< The user stopped it, it ends its parts in work
        QString endText;        ///< The end, the failure or the stop (read when it is no longer running)
    };

    /// The state of the work of the surface: the start, each PROGRESS_STEP percent, the stop and the end are told once
    /// each, a call that changes none of them says nothing. Without a screen reader the work is forgotten: a client that
    /// comes in the middle of it is told that it runs
    void updateWork(const Work& work);

    /// The caller has a work to tell about (its texts are made only then): a client is active, or the work of before has
    /// to be forgotten
    bool isWorkWanted() const;

    /// The last text sent and the number of the events sent (tests)
    const QString& getLastText() const { return m_lastText; }
    int getEventCount() const { return m_eventCount; }

private:
    void onTurn();

    QPointer<QWidget> m_widget;
    QStringList m_texts;
    QString m_lastText;
    int m_progressStep = 0;         ///< The last told step (1 = 10 %)
    int m_eventCount = 0;
    bool m_isTurnQueued = false;
    bool m_isWorking = false;       ///< The start of the work was told, its end was not
    bool m_isStopTold = false;
};

}   // namespace pdf

#endif // PDFAPPOCRANNOUNCER_H
