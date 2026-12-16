#pragma once

#include "messageretrymanager.h"
#include "../store/localstore.h"

class MessageService : public QObject
{
    Q_OBJECT

public:
    enum class ContactType { Friend = 0, Group = 1 };
    Q_ENUM(ContactType)

    MessageService(qint64 uid, LocalStore &store, int retry_ms = 5000);
    void send(ContactType type, qint64 peer, const QString &body, int kind);
    void handleMessage(const Protocol::MessageData &msg);
    void reportState(qint64 id, Protocol::MessageState state);
    void reject(const QString &request, const QString &reason);

signals:
    void sendRequested(Protocol::MessageType type, const QJsonObject &data, const QString &request);
    void outgoingReady(const LocalMessage &message);
    void received(ContactType type, qint64 peer, const LocalMessage &message, bool profile_missing);
    void sent(ContactType type, qint64 peer, const LocalMessage &message);
    void failed(const QString &request, const QString &reason);
    void stateChanged(qint64 id, int state);

private:
    void receive(ContactType type, qint64 peer, LocalMessage message);
    void fail(const QString &request, const QString &reason);

    const qint64 m_uid;
    MessageRepository &m_messageRepo;
    const FriendRepository &m_friendRepo;
    const GroupRepository &m_groupRepo;
    MessageRetryManager m_retry;
};
