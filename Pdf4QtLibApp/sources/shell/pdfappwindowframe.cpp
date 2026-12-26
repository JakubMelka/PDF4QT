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

#include "pdfappwindowframe.h"
#include "pdfapplifetimetokens.h"
#include "pdfdeferreddeletion.h"

#include "pdfcomponentwindow.h"

#include <QGuiApplication>
#include <QMouseEvent>
#include <QWidget>
#include <QWindow>

#include <utility>

#if defined(Q_OS_WIN)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#endif

namespace pdf
{

/// Constants of the frame
class PDFAppWindowFrameHelper
{
public:
    PDFAppWindowFrameHelper() = delete;

    /// Resize border in logical pixels: the 6 px above the shape of the tabs,
    /// the same on the other edges of the client area
    static constexpr int RESIZE_BORDER = 6;

#if defined(Q_OS_WIN)
    /// Edges of the monitor of the window, where an auto-hide taskbar (or another
    /// auto-hide application bar) is
    static Qt::Edges getAutoHideTaskbarEdges(HWND hwnd)
    {
        APPBARDATA state = { };
        state.cbSize = sizeof(state);
        if (!(SHAppBarMessage(ABM_GETSTATE, &state) & ABS_AUTOHIDE))
        {
            return Qt::Edges();
        }

        const HMONITOR monitor = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
        MONITORINFO monitorInfo = { };
        monitorInfo.cbSize = sizeof(monitorInfo);
        if (!monitor || !GetMonitorInfoW(monitor, &monitorInfo))
        {
            return Qt::Edges();
        }

        Qt::Edges edges;
        const std::pair<UINT, Qt::Edge> appBarEdges[] = { { ABE_LEFT, Qt::LeftEdge }, { ABE_TOP, Qt::TopEdge }, { ABE_RIGHT, Qt::RightEdge }, { ABE_BOTTOM, Qt::BottomEdge } };
        for (const auto& appBarEdge : appBarEdges)
        {
            APPBARDATA data = { };
            data.cbSize = sizeof(data);
            data.uEdge = appBarEdge.first;
            data.rc = monitorInfo.rcMonitor;
            if (SHAppBarMessage(ABM_GETAUTOHIDEBAREX, &data))
            {
                edges |= appBarEdge.second;
            }
        }
        return edges;
    }
#endif
};

QRect PDFAppWindowFrame::adjustMaximizedClientRect(const QRect& clientRect, Qt::Edges autoHideTaskbarEdges)
{
    const int inset = AUTO_HIDE_TASKBAR_INSET;
    const QRect result = clientRect.adjusted(autoHideTaskbarEdges.testFlag(Qt::LeftEdge) ? inset : 0, autoHideTaskbarEdges.testFlag(Qt::TopEdge) ? inset : 0,
                                             autoHideTaskbarEdges.testFlag(Qt::RightEdge) ? -inset : 0, autoHideTaskbarEdges.testFlag(Qt::BottomEdge) ? -inset : 0);
    return result.isValid() ? result : clientRect;
}

PDFAppWindowFrame::PDFAppWindowFrame(QWidget* window, PDFAppTopBar* topBar) :
    BaseClass(window),
    m_window(window),
    m_topBar(topBar),
    m_mode(getPlatformMode())
{

}

PDFAppWindowFrame::~PDFAppWindowFrame()
{
    // The filter is removed from a window, which outlives the frame
    if (m_filteredWindow)
    {
        m_filteredWindow->removeEventFilter(this);
    }
}

PDFAppWindowFrame::Mode PDFAppWindowFrame::getPlatformMode()
{
    const QString platform = QGuiApplication::platformName();

#if defined(Q_OS_WIN)
    if (platform == QLatin1String("windows"))
    {
        return Mode::Windows;
    }
#elif defined(Q_OS_MACOS)
    if (platform == QLatin1String("cocoa"))
    {
        return Mode::MacOS;
    }
#endif

    if (platform.startsWith(QLatin1String("xcb")) || platform.startsWith(QLatin1String("wayland")))
    {
        return Mode::Client;
    }

    return Mode::None;
}

PDFWindowControls* PDFAppWindowFrame::getControls() const
{
    return m_topBar ? m_topBar->getWindowControls() : nullptr;
}

void PDFAppWindowFrame::initialize()
{
    if (!m_window)
    {
        return;
    }

    switch (m_mode)
    {
        case Mode::Windows:
        {
#if defined(Q_OS_WIN)
            // The normal styles stay (snapping, shadow, system menu); the title bar is
            // removed by WM_NCCALCSIZE, which is sent again by the change of the frame.
            // The native window is never created here: a window created before it is
            // shown gets no position from Qt (it appeared beyond the screens), it is
            // framed when Qt creates it (the window calls this at QEvent::WinIdChange)
            const WId windowId = m_window->internalWinId();
            if (windowId && m_framedWindowId != windowId)
            {
                m_framedWindowId = windowId;
                SetWindowPos(reinterpret_cast<HWND>(windowId), nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_NOACTIVATE);
            }
#endif
            break;
        }

        case Mode::Client:
            // Linux: no decoration of the window manager or of the compositor (client
            // side decoration of Wayland is the top bar of the window); a change of the
            // flags creates a new native window, it is called again then (WinIdChange)
            if (!m_window->windowFlags().testFlag(Qt::FramelessWindowHint))
            {
                m_window->setWindowFlag(Qt::FramelessWindowHint, true);
            }
            installWindowFilter();
            break;

        case Mode::MacOS:
            // The content extends into the title bar, the traffic lights of the system stay
            if (!m_window->windowFlags().testFlags(Qt::ExpandedClientAreaHint | Qt::NoTitleBarBackgroundHint))
            {
                m_window->setWindowFlags(m_window->windowFlags() | Qt::ExpandedClientAreaHint | Qt::NoTitleBarBackgroundHint);
            }
            if (PDFWindowControls* controls = getControls())
            {
                controls->setSystemButtons(true);
            }
            installWindowFilter();
            break;

        case Mode::None:
            break;
    }
}

void PDFAppWindowFrame::installWindowFilter()
{
    if (!m_window)
    {
        return;
    }

    // The window of the widget receives all mouse events, also those over children.
    // It exists, when the widget is created (shown); the window calls initialize
    // again then (QEvent::WinIdChange), a native window is never created here
    QWindow* windowHandle = m_window->internalWinId() ? m_window->windowHandle() : nullptr;
    if (windowHandle && m_filteredWindow != windowHandle)
    {
        if (m_filteredWindow)
        {
            m_filteredWindow->removeEventFilter(this);
        }
        m_filteredWindow = windowHandle;

        // The QWindow is outside the subtree of the frame: the filter goes through the helper (step A)
        PDFDeferredDeletion::installEventFilter(windowHandle, this, this);
    }
}

int PDFAppWindowFrame::getResizeBorder() const
{
    return m_mode == Mode::MacOS ? 0 : PDFAppWindowFrameHelper::RESIZE_BORDER;
}

PDFAppHitTestResult PDFAppWindowFrame::hitTest(const QPoint& windowPosition) const
{
    if (!m_window || !m_topBar)
    {
        return PDFAppHitTestResult::Client;
    }

    PDFAppHitTestInput input = m_topBar->createHitTestInput(m_window, windowPosition);
    input.isMaximized = m_window->isMaximized();
    input.isFullScreen = m_window->isFullScreen();
    input.isResizable = m_window->minimumSize() != m_window->maximumSize();
    input.resizeBorder = getResizeBorder();
    input.hasSideBorders = m_mode != Mode::Windows;

    // A window of a fixed size has no Snap Layouts, also before the window controls
    // have heard of it (they learn it from the state events of the window, a change
    // of the minimal or maximal size sends none)
    if (!input.isResizable && !input.maximizeButtonRect.isEmpty())
    {
        input.interactiveRects << input.maximizeButtonRect;
        input.maximizeButtonRect = QRect();
    }
    return PDFAppHitTest::hitTest(input);
}

bool PDFAppWindowFrame::isNativeNormalState() const
{
#if defined(Q_OS_WIN)
    if (m_mode == Mode::Windows && m_window && m_window->internalWinId())
    {
        const HWND hwnd = reinterpret_cast<HWND>(m_window->internalWinId());
        return !IsZoomed(hwnd) && !IsIconic(hwnd);
    }
#endif
    return true;
}

void PDFAppWindowFrame::startSystemMove()
{
    if (!m_window || (m_mode != Mode::Client && m_mode != Mode::MacOS))
    {
        return;
    }

    if (QWindow* windowHandle = m_window->windowHandle())
    {
        windowHandle->startSystemMove();
    }
}

void PDFAppWindowFrame::updateCursor(const QPoint& windowPosition)
{
    if (!m_window)
    {
        return;
    }

    const Qt::CursorShape shape = PDFAppHitTest::getCursorShape(hitTest(windowPosition));
    if (shape == Qt::ArrowCursor)
    {
        releaseCursor();
    }
    else if (m_cursorToken)
    {
        m_cursorToken->setCursor(shape);
    }
    else
    {
        m_cursorToken = new PDFAppCursorToken(this, m_window, shape);
    }
}

void PDFAppWindowFrame::releaseCursor()
{
    // The token gives the cursor of the window back (unsetCursor) and goes (a token has no hook)
    if (PDFAppCursorToken* token = m_cursorToken.data())
    {
        m_cursorToken = nullptr;
        token->releaseToken();
        delete token;
    }
}

bool PDFAppWindowFrame::eventFilter(QObject* watched, QEvent* event)
{
    if (watched != m_filteredWindow || !m_window || m_mode != Mode::Client)
    {
        return BaseClass::eventFilter(watched, event);
    }

    switch (event->type())
    {
        case QEvent::MouseMove:
        {
            const QMouseEvent* mouseEvent = static_cast<const QMouseEvent*>(event);
            if (mouseEvent->buttons() == Qt::NoButton)
            {
                updateCursor(mouseEvent->position().toPoint());
            }
            break;
        }

        case QEvent::MouseButtonPress:
        {
            const QMouseEvent* mouseEvent = static_cast<const QMouseEvent*>(event);
            if (mouseEvent->button() == Qt::LeftButton)
            {
                const Qt::Edges edges = PDFAppHitTest::getEdges(hitTest(mouseEvent->position().toPoint()));
                QWindow* windowHandle = m_window->windowHandle();
                if (edges && windowHandle && windowHandle->startSystemResize(edges))
                {
                    return true;
                }
            }
            break;
        }

        case QEvent::Leave:
            releaseCursor();
            break;

        default:
            break;
    }

    return BaseClass::eventFilter(watched, event);
}

void PDFAppWindowFrame::clearPress()
{
    if (PDFWindowControls* controls = getControls())
    {
        controls->setPressedButton(std::nullopt);
    }
}

QPoint PDFAppWindowFrame::getWindowPosition(quintptr hwnd, int x, int y) const
{
#if defined(Q_OS_WIN)
    POINT point = { x, y };
    ScreenToClient(reinterpret_cast<HWND>(hwnd), &point);
    const QWindow* windowHandle = m_window->windowHandle();
    const qreal devicePixelRatio = windowHandle ? windowHandle->devicePixelRatio() : m_window->devicePixelRatioF();
    return PDFAppHitTest::toLogicalPosition(QPoint(point.x, point.y), devicePixelRatio);
#else
    Q_UNUSED(hwnd);
    return QPoint(x, y);
#endif
}

bool PDFAppWindowFrame::handleNativeEvent(const QByteArray& eventType, void* message, qintptr* result)
{
#if defined(Q_OS_WIN)
    if (m_mode != Mode::Windows || !m_window || !message || !result || eventType != QByteArrayLiteral("windows_generic_MSG"))
    {
        return false;
    }

    // The messages come from the native window of the widget (QWidget::nativeEvent).
    // Its id is not compared with internalWinId: a change of the flags of the window
    // clears the id of the widget until the next show, and the frame changed in
    // between (WM_NCCALCSIZE) must keep the window without the title bar
    MSG* msg = static_cast<MSG*>(message);
    const HWND hwnd = msg->hwnd;
    if (!hwnd || GetAncestor(hwnd, GA_ROOT) != hwnd)
    {
        return false;
    }

    using Kind = PDFWindowControls::Kind;
    PDFWindowControls* controls = getControls();

    switch (msg->message)
    {
        case WM_NCCALCSIZE:
        {
            if (msg->wParam != TRUE)
            {
                return false;
            }

            // The frame of the system keeps the left, right and bottom edge (resize,
            // shadow); the title bar is the top bar of the window
            NCCALCSIZE_PARAMS* params = reinterpret_cast<NCCALCSIZE_PARAMS*>(msg->lParam);
            const LONG originalTop = params->rgrc[0].top;
            const LRESULT defaultResult = DefWindowProcW(hwnd, WM_NCCALCSIZE, msg->wParam, msg->lParam);
            if (defaultResult != 0)
            {
                *result = defaultResult;
                return true;
            }

            params->rgrc[0].top = originalTop;
            if (IsZoomed(hwnd) && !m_window->isFullScreen())
            {
                // A maximized window reaches beyond the screen by its frame
                const UINT dpi = GetDpiForWindow(hwnd);
                params->rgrc[0].top += GetSystemMetricsForDpi(SM_CYFRAME, dpi) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);

                // The work area of an auto-hide taskbar is the whole monitor: the
                // window leaves the edge of the taskbar free, so the pointer shows it
                const Qt::Edges taskbarEdges = PDFAppWindowFrameHelper::getAutoHideTaskbarEdges(hwnd);
                if (taskbarEdges)
                {
                    RECT& client = params->rgrc[0];
                    const QRect adjusted = adjustMaximizedClientRect(QRect(QPoint(client.left, client.top), QPoint(client.right - 1, client.bottom - 1)), taskbarEdges);
                    client.left = adjusted.left();
                    client.top = adjusted.top();
                    client.right = adjusted.right() + 1;
                    client.bottom = adjusted.bottom() + 1;
                }
            }
            *result = 0;
            return true;
        }

        case WM_NCHITTEST:
        {
            // The edges of the frame of the system
            const LRESULT defaultResult = DefWindowProcW(hwnd, WM_NCHITTEST, msg->wParam, msg->lParam);
            if (defaultResult != HTCLIENT)
            {
                *result = defaultResult;
                return true;
            }

            switch (hitTest(getWindowPosition(quintptr(hwnd), GET_X_LPARAM(msg->lParam), GET_Y_LPARAM(msg->lParam))))
            {
                case PDFAppHitTestResult::Client:
                    *result = HTCLIENT;
                    break;
                case PDFAppHitTestResult::Caption:
                    *result = HTCAPTION;
                    break;
                case PDFAppHitTestResult::MaximizeButton:
                    *result = HTMAXBUTTON;
                    break;
                case PDFAppHitTestResult::Top:
                    *result = HTTOP;
                    break;
                case PDFAppHitTestResult::TopLeft:
                    *result = HTTOPLEFT;
                    break;
                case PDFAppHitTestResult::TopRight:
                    *result = HTTOPRIGHT;
                    break;
                case PDFAppHitTestResult::Left:
                    *result = HTLEFT;
                    break;
                case PDFAppHitTestResult::Right:
                    *result = HTRIGHT;
                    break;
                case PDFAppHitTestResult::Bottom:
                    *result = HTBOTTOM;
                    break;
                case PDFAppHitTestResult::BottomLeft:
                    *result = HTBOTTOMLEFT;
                    break;
                case PDFAppHitTestResult::BottomRight:
                    *result = HTBOTTOMRIGHT;
                    break;
            }
            return true;
        }

        case WM_NCMOUSEMOVE:
        case WM_NCMOUSEHOVER:
        {
            if (controls)
            {
                if (msg->wParam == HTMAXBUTTON)
                {
                    controls->setHoveredButton(Kind::Maximize);

                    // WM_NCMOUSELEAVE clears the hover
                    TRACKMOUSEEVENT track = { };
                    track.cbSize = sizeof(track);
                    track.dwFlags = TME_LEAVE | TME_NONCLIENT;
                    track.hwndTrack = hwnd;
                    TrackMouseEvent(&track);
                }
                else
                {
                    controls->setHoveredButton(std::nullopt);
                }
            }

            // The system shows the Snap Layouts (default processing)
            return false;
        }

        case WM_NCMOUSELEAVE:
            if (controls)
            {
                controls->setHoveredButton(std::nullopt);
                controls->setPressedButton(std::nullopt);
            }
            return false;

        case WM_NCLBUTTONDOWN:
        case WM_NCLBUTTONDBLCLK:
            if (msg->wParam == HTMAXBUTTON && controls)
            {
                // Consumed: Windows would draw its own button
                controls->setPressedButton(Kind::Maximize);
                *result = 0;
                return true;
            }
            clearPress();
            return false;

        case WM_NCLBUTTONUP:
            if (msg->wParam == HTMAXBUTTON && controls && controls->getPressedButton() == Kind::Maximize)
            {
                // The press is cleared first: the slot of the signal may delete the group
                controls->setPressedButton(std::nullopt);
                controls->activate(Kind::Maximize);
                *result = 0;
                return true;
            }
            clearPress();
            return false;

        case WM_NCRBUTTONDOWN:
        case WM_NCRBUTTONUP:
            if (msg->wParam == HTCAPTION)
            {
                // Both are consumed: the default processing tracks the button and opens the system menu
                *result = 0;
                if (msg->message == WM_NCRBUTTONUP)
                {
                    Q_EMIT captionMenuRequested(m_window->mapToGlobal(getWindowPosition(quintptr(hwnd), GET_X_LPARAM(msg->lParam), GET_Y_LPARAM(msg->lParam))));
                }
                return true;
            }
            return false;

        case WM_LBUTTONUP:
        case WM_CAPTURECHANGED:
            clearPress();
            return false;

        case WM_ACTIVATE:
            if (LOWORD(msg->wParam) == WA_INACTIVE)
            {
                clearPress();
            }
            return false;

        default:
            break;
    }

    return false;
#else
    Q_UNUSED(eventType);
    Q_UNUSED(message);
    Q_UNUSED(result);
    return false;
#endif
}

}   // namespace pdf

#include "moc_pdfappwindowframe.cpp"
