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

#ifndef OCRACCESSIBILITYCLIENT_H
#define OCRACCESSIBILITYCLIENT_H

#include <QAccessible>
#include <QPointer>
#include <QStringList>
#include <QtGlobal>

namespace pdftest
{

/// A client of the accessibility for the time of a row: QAccessible is active and the announcements are recorded (the
/// text of each QAccessibleAnnouncementEvent; an assertive one is counted apart). The destructor gives back the handler
/// and the active state it found, both belong to the whole process. One client at a time.
class OcrAccessibilityClient
{
public:
    OcrAccessibilityClient() :
        m_wasActive(QAccessible::isActive())
    {
        Q_ASSERT(!s_current);
        s_current = this;
        m_previousHandler = QAccessible::installUpdateHandler(&OcrAccessibilityClient::handle);
        QAccessible::setActive(true);
    }

    ~OcrAccessibilityClient()
    {
        QAccessible::setActive(m_wasActive);
        QAccessible::installUpdateHandler(m_previousHandler);
        s_current = nullptr;
    }

    OcrAccessibilityClient(const OcrAccessibilityClient&) = delete;
    OcrAccessibilityClient& operator=(const OcrAccessibilityClient&) = delete;

    const QStringList& getAnnouncements() const { return m_announcements; }
    int getAssertiveCount() const { return m_assertive; }

    /// The object of the last announcement
    QObject* getLastObject() const { return m_lastObject.data(); }

    /// An announcement contains the text
    bool isAnnounced(const QString& text) const
    {
        for (const QString& announcement : m_announcements)
        {
            if (announcement.contains(text))
            {
                return true;
            }
        }
        return false;
    }

    void clear()
    {
        m_announcements.clear();
        m_assertive = 0;
        m_lastObject.clear();
    }

private:
    static void handle(QAccessibleEvent* event)
    {
        if (s_current && event && event->type() == QAccessible::Announcement)
        {
            const QAccessibleAnnouncementEvent* announcement = static_cast<const QAccessibleAnnouncementEvent*>(event);
            s_current->m_announcements << announcement->message();
            s_current->m_assertive += announcement->politeness() == QAccessible::AnnouncementPoliteness::Assertive ? 1 : 0;
            s_current->m_lastObject = event->object();
        }
        if (s_current && s_current->m_previousHandler)
        {
            s_current->m_previousHandler(event);
        }
    }

    static inline OcrAccessibilityClient* s_current = nullptr;

    bool m_wasActive = false;
    QAccessible::UpdateHandler m_previousHandler = nullptr;
    QStringList m_announcements;
    int m_assertive = 0;
    QPointer<QObject> m_lastObject;
};

}   // namespace pdftest

#endif // OCRACCESSIBILITYCLIENT_H
