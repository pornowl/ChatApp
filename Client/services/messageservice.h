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
    void cancel(const QString &request) { m_retry.finish(request); }
    void pause();
    void recover();
    bool send(ContactType type, qint64 peer, const QString &body, int kind);
    void handleMessage(const Protocol::MessageData &msg);
    bool readConversation(ContactType type, qint64 peer);
    bool reportState(qint64 id, Protocol::MessageState state);
    void reject(const QString &request, const QString &reason);

signals:
    void storageError(const QString &reason);
    void sendRequested(Protocol::MessageType type, const QJsonObject &data, const QString &request);
    void outgoingReady(const LocalMessage &message);
    void received(ContactType type, qint64 peer, const LocalMessage &message, bool profile_missing);
    void sent(ContactType type, qint64 peer, const LocalMessage &message);
    void failed(const QString &request, const QString &reason);
    void stateChanged(qint64 id, int state);

private:
    void sendReadReceipts(const QList<qint64> &ids);
    void transmit(ContactType type, qint64 peer, const LocalMessage &message);
    void receive(ContactType type, qint64 peer, LocalMessage message, bool groupAck = false);
    void applyStatus(Protocol::MessageStatus status);
    void acknowledgeGroup(qint64 group, qint64 id);
    void fail(const QString &request, const QString &reason);

    const qint64 m_uid;
    MessageRepository &m_messageRepo;
    const FriendRepository &m_friendRepo;
    const GroupRepository &m_groupRepo;
    MessageRetryManager m_retry;
    bool m_paused = false;
    QHash<qint64, Protocol::MessageStatus> m_earlyStatus;
};
