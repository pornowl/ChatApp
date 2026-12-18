#include "windowtitlebar.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QIcon>
#include <QMouseEvent>
#include <QToolButton>

WindowTitleBar::WindowTitleBar(const QString &title, Kind kind, QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("windowTitleBar"));
    setFixedHeight(36);

    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(12, 0, 0, 0);
    layout->setSpacing(0);

    auto *app_icon = new QLabel(this);
    app_icon->setPixmap(QIcon(QStringLiteral(":/app.ico")).pixmap(16, 16));
    app_icon->setFixedSize(16, 16);
    layout->addWidget(app_icon);
    layout->addSpacing(8);

    m_title = new QLabel(title, this);
    layout->addWidget(m_title);
    layout->addStretch(1);

    m_theme = new QToolButton(this);
    m_theme->setObjectName(QStringLiteral("btnTitleTheme"));
    m_theme->setText(QStringLiteral("☾"));
    m_theme->setToolTip(QStringLiteral("切换深色/浅色"));
    m_theme->hide();   // 默认隐藏；只有主窗口提供全局主题切换
    connect(m_theme, &QToolButton::clicked, this, &WindowTitleBar::themeToggleRequested);

    layout->addWidget(m_theme);
    if (kind == Kind::Window)
    {
        auto *min = new QToolButton(this);
        min->setObjectName(QStringLiteral("btnTitleMin"));
        min->setText(QStringLiteral("—"));
        min->setToolTip(QStringLiteral("最小化"));
        connect(min, &QToolButton::clicked, this, &WindowTitleBar::minimizeRequested);
        layout->addWidget(min);
    }

    m_max = new QToolButton(this);
    m_max->setObjectName(QStringLiteral("btnTitleMax"));
    m_max->setText(QStringLiteral("□"));
    m_max->setToolTip(QStringLiteral("最大化"));
    connect(m_max, &QToolButton::clicked, this, &WindowTitleBar::maximizeRequested);

    auto *close = new QToolButton(this);
    close->setObjectName(QStringLiteral("btnTitleClose"));
    close->setText(QStringLiteral("×"));
    close->setToolTip(QStringLiteral("关闭"));
    connect(close, &QToolButton::clicked, this, &WindowTitleBar::closeRequested);

    layout->addWidget(m_max);
    layout->addWidget(close);
}

void WindowTitleBar::setTitle(const QString &title)
{
    m_title->setText(title);
}

void WindowTitleBar::setMaximized(bool maximized)
{
    m_max->setText(maximized ? QStringLiteral("❐") : QStringLiteral("□"));
    m_max->setToolTip(maximized ? QStringLiteral("还原") : QStringLiteral("最大化"));
}

void WindowTitleBar::setMaximizeVisible(bool visible)
{
    m_allow_maximize = visible;
    m_max->setVisible(visible);
}

void WindowTitleBar::setThemeVisible(bool visible)
{
    if (m_theme)
        m_theme->setVisible(visible);
}

void WindowTitleBar::setDark(bool dark)
{
    if (m_theme)
        m_theme->setText(dark ? QStringLiteral("☀") : QStringLiteral("☾"));
}

void WindowTitleBar::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton && window())
    {
        m_dragging = true;
        m_drag_offset = event->globalPosition().toPoint() - window()->frameGeometry().topLeft();
        event->accept();
    }
    QWidget::mousePressEvent(event);
}

void WindowTitleBar::mouseMoveEvent(QMouseEvent *event)
{
    if (m_dragging && (event->buttons() & Qt::LeftButton) && window())
    {
        if (window()->isMaximized())
            window()->showNormal();
        window()->move(event->globalPosition().toPoint() - m_drag_offset);
        event->accept();
    }
    QWidget::mouseMoveEvent(event);
}

void WindowTitleBar::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (m_allow_maximize && event->button() == Qt::LeftButton)
    {
        emit maximizeRequested();
        event->accept();
        return;
    }
    QWidget::mouseDoubleClickEvent(event);
}
