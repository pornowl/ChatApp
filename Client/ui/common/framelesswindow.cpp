#include "framelesswindow.h"
#include "theme.h"
#include "windoweffects.h"
#include "windowtitlebar.h"

#include <QEvent>
#include <QGuiApplication>
#include <QIcon>
#include <QLayout>
#include <QScreen>
#include <QSizeGrip>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <windowsx.h>
#endif

FramelessWindow::FramelessWindow(QWidget *parent)
    : QWidget(parent, Qt::Window | Qt::FramelessWindowHint)
{
}

void FramelessWindow::setupFrame(const QString &title, bool showThemeButton)
{
    Q_ASSERT(!m_bar);
    setWindowTitle(title);
    setWindowIcon(QIcon(QStringLiteral(":/app.ico")));
    m_bar = new WindowTitleBar(title, WindowTitleBar::Kind::Window, this);
    m_bar->setThemeVisible(showThemeButton);
    if (layout())
        layout()->setContentsMargins(1, 1 + m_bar->height(), 1, 1);

    connect(this, &QWidget::windowTitleChanged, m_bar, &WindowTitleBar::setTitle);
    connect(m_bar, &WindowTitleBar::minimizeRequested, this, &QWidget::showMinimized);
    connect(m_bar, &WindowTitleBar::closeRequested, this, &QWidget::close);
    connect(m_bar, &WindowTitleBar::themeToggleRequested, &AppTheme::instance(), &AppTheme::toggle);
    connect(&AppTheme::instance(), &AppTheme::modeChanged, this, &FramelessWindow::applyFrameTheme);

    const bool resizable = minimumSize() != maximumSize();
    m_bar->setMaximizeVisible(resizable);
    if (resizable)
        enableResizing();

    updateFrame();
    applyFrameTheme();
    if (QScreen *screen = QGuiApplication::primaryScreen())
        move(screen->availableGeometry().center() - rect().center());
}

void FramelessWindow::applyFrameTheme()
{
    const bool dark = AppTheme::instance().isDark();
    m_bar->setDark(dark);
    WindowEffects::apply(this, dark);
}

void FramelessWindow::enableResizing()
{
    connect(m_bar, &WindowTitleBar::maximizeRequested, this, [this] {
        if (isMaximized())
            showNormal();
        else
            showMaximized();
    });
    m_grip = new QSizeGrip(this);
    m_grip->setFixedSize(18, 18);
    m_grip->setCursor(Qt::SizeFDiagCursor);

#ifdef Q_OS_WIN
    // Qt 的无边框窗口是 WS_POPUP，没有 WS_THICKFRAME；
    // 只有补上 WS_THICKFRAME，Windows 才会把 WM_NCHITTEST 返回的
    // HTLEFT/HTRIGHT/... 真正当作系统缩放操作。Qt 对 FramelessWindowHint
    // 的 WM_NCCALCSIZE 处理仍会把客户区铺满整个窗口，不会多出系统边框。
    if (QGuiApplication::platformName() == QStringLiteral("windows"))
    {
        if (HWND hwnd = reinterpret_cast<HWND>(winId()))
        {
            const LONG_PTR style = GetWindowLongPtr(hwnd, GWL_STYLE);
            if (!(style & WS_THICKFRAME))
            {
                SetWindowLongPtr(hwnd, GWL_STYLE, style | WS_THICKFRAME);
                SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                             SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE
                                 | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
            }
        }
    }
#endif
}

void FramelessWindow::updateFrame()
{
    if (!m_bar)
        return;
    m_bar->setGeometry(1, 1, qMax(0, width() - 2), m_bar->height());
    m_bar->setMaximized(isMaximized());
    m_bar->raise();
    if (m_grip)
    {
        m_grip->move(width() - m_grip->width() - 2, height() - m_grip->height() - 2);
        m_grip->setVisible(!isMaximized() && !isFullScreen());
        m_grip->raise();
    }
}

void FramelessWindow::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    updateFrame();
}

void FramelessWindow::changeEvent(QEvent *event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::WindowStateChange)
        updateFrame();
}

bool FramelessWindow::nativeEvent(const QByteArray &eventType, void *message, qintptr *result)
{
#ifdef Q_OS_WIN
    if (m_grip && result && (eventType == "windows_generic_MSG" || eventType == "windows_dispatcher_MSG"))
    {
        MSG *msg = static_cast<MSG *>(message);
        if (msg && msg->message == WM_NCHITTEST && !isMaximized() && !isFullScreen())
        {
            RECT rect;
            if (GetWindowRect(msg->hwnd, &rect))
            {
                const int x = GET_X_LPARAM(msg->lParam);
                const int y = GET_Y_LPARAM(msg->lParam);

                // 只在窗口矩形内判断；边框宽度按 DPI 缩放
                if (x >= rect.left && x < rect.right
                    && y >= rect.top && y < rect.bottom)
                {
                    const int border = qMax(4, qRound(6 * devicePixelRatioF()));
                    const bool left = x < rect.left + border;
                    const bool right = x >= rect.right - border;
                    const bool top = y < rect.top + border;
                    const bool bottom = y >= rect.bottom - border;

                    LRESULT hit = 0;
                    if (top && left)
                        hit = HTTOPLEFT;
                    else if (top && right)
                        hit = HTTOPRIGHT;
                    else if (bottom && left)
                        hit = HTBOTTOMLEFT;
                    else if (bottom && right)
                        hit = HTBOTTOMRIGHT;
                    else if (left)
                        hit = HTLEFT;
                    else if (right)
                        hit = HTRIGHT;
                    else if (top)
                        hit = HTTOP;
                    else if (bottom)
                        hit = HTBOTTOM;

                    if (hit != 0)
                    {
                        *result = static_cast<qintptr>(hit);
                        return true;
                    }
                }
            }
        }
    }
#endif
    return QWidget::nativeEvent(eventType, message, result);
}
