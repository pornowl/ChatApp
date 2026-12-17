#include "messageretrymanager.h"

#include <QTimer>

MessageRetryManager::MessageRetryManager(QObject *parent, int timeout_ms)
    : QObject(parent), m_timeout_ms(timeout_ms)
{
}

void MessageRetryManager::send(Protocol::MessageType type, const QJsonObject &data,
                               const QString &request_id)
{
    if (request_id.isEmpty() || m_timers.contains(request_id))
        return;

    auto *timer = new QTimer(this);
    m_timers.insert(request_id, timer);

    // 首次发送计入总次数，最后一次发送后仍需等待回执。
    connect(timer, &QTimer::timeout, this,
            [this, type, data, request_id, attempts = 1]() mutable
    {
        if (attempts >= MaxAttempts)
        {
            finish(request_id);
            emit sendFailed(request_id);
            return;
        }

        // 服务端按发送者和 request_id 去重。
        ++attempts;
        emit sendRequested(type, data, request_id);
    });

    timer->start(m_timeout_ms);
    emit sendRequested(type, data, request_id);
}

bool MessageRetryManager::finish(const QString &request_id)
{
    if (auto *timer = m_timers.take(request_id))
    {
        timer->stop();
        timer->deleteLater();
        return true;
    }
    return false;
}

void MessageRetryManager::pause()
{
    const auto requests = m_timers.keys();
    for (const auto &id : requests)
        finish(id);
}
