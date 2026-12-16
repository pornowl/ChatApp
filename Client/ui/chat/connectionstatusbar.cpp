#include "connectionstatusbar.h"
#include <QEvent>
#include <QLayout>

ConnectionStatusBar::ConnectionStatusBar(QWidget *parent) : QLabel(parent)
{
    setAlignment(Qt::AlignCenter);
    setWordWrap(true);
    setTextFormat(Qt::PlainText);
    setAttribute(Qt::WA_TransparentForMouseEvents);
    hide();
    parent->installEventFilter(this);
    m_hideTimer.setSingleShot(true);
    connect(&m_hideTimer, &QTimer::timeout, this, &QWidget::hide);
}

bool ConnectionStatusBar::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == parentWidget() && event->type() == QEvent::Resize)
        resize(parentWidget()->width(), height());
    return QLabel::eventFilter(watched, event);
}

void ConnectionStatusBar::present(const QString &text, const QString &color)
{
    m_hideTimer.stop();
    setStyleSheet(QStringLiteral("background:%1; color:#333; font-size:12px; padding:4px;").arg(color));
    setText(text);
    const auto *layout = parentWidget()->layout();
    const int top = layout ? layout->contentsMargins().top() : 0;
    setGeometry(0, top, parentWidget()->width(), 30);
    show();
    raise();
}

void ConnectionStatusBar::connectionLost()
{
    present(tr("连接已断开，正在重连..."), QStringLiteral("#fff3cd"));
}

void ConnectionStatusBar::sessionRestored()
{
    present(tr("已恢复连接"), QStringLiteral("#d1e7dd"));
    m_hideTimer.start(2000);
}

void ConnectionStatusBar::sessionExpired(const QString &reason)
{
    present(reason.isEmpty() ? tr("会话已过期，请重启客户端重新登录") : reason,
            QStringLiteral("#f8d7da"));
}
