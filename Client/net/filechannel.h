#pragma once

#include "chatclient.h"
#include <QPointer>

// 按需建立一个独立的 TLS 连接。准备期间只排队上传申请和下载请求，不缓存文件内容。
class FileChannel final : public QObject
{
    Q_OBJECT
public:
    explicit FileChannel(ChatClient *chat, QObject *parent = nullptr);
    QString send(Protocol::MessageType type, const QJsonObject &data);
    qint64 pendingBytes() const;
    void setReadPaused(bool paused);
    bool ready() const { return m_state == State::Ready; }

signals:
    void messageReceived(const Protocol::MessageData &message);
    void interrupted();
    void retryAvailable();

private:
    enum class State { Idle, Ticket, Connecting, Binding, Ready };
    void acceptTicket(const Protocol::MessageData &message);
    void receive(const Protocol::MessageData &message);
    void reset();

    QPointer<ChatClient> m_chat;
    ChatClient *m_file = nullptr;
    State m_state = State::Idle;
    QString m_request;
    QList<Protocol::MessageData> m_pending;
    QTimer m_timeout;
    bool m_paused = false;
};
