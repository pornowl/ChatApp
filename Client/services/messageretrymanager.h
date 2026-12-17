#pragma once

#include <QHash>
#include <QObject>
#include "protocol.h"

class QTimer;

class MessageRetryManager : public QObject
{
    Q_OBJECT

public:
    explicit MessageRetryManager(QObject *parent = nullptr, int timeout_ms = 5000);

    void send(Protocol::MessageType type, const QJsonObject &data, const QString &request_id);
    void pause();
    bool finish(const QString &request_id);

signals:
    void sendRequested(Protocol::MessageType type, const QJsonObject &data, const QString &request_id);
    void sendFailed(const QString &request_id);

private:
    static constexpr int MaxAttempts = 3;
    const int m_timeout_ms;
    QHash<QString, QTimer *> m_timers;
};
