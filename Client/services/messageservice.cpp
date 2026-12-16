#include "messageservice.h"

#include <QDateTime>
#include <QUuid>

using Protocol::MessageState;
using Protocol::MessageType;

MessageService::MessageService(qint64 uid, LocalStore &store, int retry_ms)
    : m_uid(uid), m_store(store), m_retry(nullptr, retry_ms)
{
    connect(&m_retry, &MessageRetryManager::sendRequested, this, &MessageService::sendRequested);
    connect(&m_retry, &MessageRetryManager::sendFailed, this,
            [this](const QString &request) { fail(request, {}); });
}

void MessageService::send(ContactType type, qint64 peer, const QString &body, int kind)
{
    if (peer <= 0)
        return;

    LocalMessage out;
    out.body = body;
    out.kind = kind;
    out.ts = QDateTime::currentMSecsSinceEpoch();
    out.is_self = true;
    out.sender_id = m_uid;
    const bool loopback = type == ContactType::Friend && peer == m_uid;
    if (loopback)
        out.state = int(MessageState::Read);
    else
        out.request_id = QUuid::createUuid().toString(QUuid::WithoutBraces);

    m_store.saveOutgoing(int(type), peer, body, out.ts, out.request_id, out.state, kind);
    // 先让界面绑定 request_id，再发起网络请求。
    emit outgoingReady(out);
    if (loopback)
    {
        out.is_self = false;
        out.state = 0;
        m_store.saveMessage(int(type), peer, false, body, out.ts, 0, {}, kind);
        emit received(type, peer, out, false);
        return;
    }

    if (type == ContactType::Group)
    {
        Protocol::GroupChatRequest req{peer, body, kind};
        m_retry.send(MessageType::Group_chat, req.toJson(), out.request_id);
    }
    else
    {
        Protocol::SingleChatRequest req{peer, body, kind};
        m_retry.send(MessageType::Single_chat, req.toJson(), out.request_id);
    }
}

template <typename Push>
static LocalMessage fromPush(const Push &push)
{
    LocalMessage message;
    message.server_id = push.msg_id;
    message.sender_id = push.from_id;
    message.body = push.text;
    message.kind = push.kind;
    message.ts = push.ts > 0 ? push.ts : QDateTime::currentMSecsSinceEpoch();
    message.request_id = push.request_id;
    return message;
}

void MessageService::handleMessage(const Protocol::MessageData &msg)
{
    switch (msg.type)
    {
    case MessageType::Single_chat:
        if (const auto push = Protocol::SingleChatPush::fromJson(msg.data))
            receive(ContactType::Friend, push->from_id == m_uid ? push->to_id : push->from_id,
                    fromPush(*push));
        break;
    case MessageType::Group_chat:
        if (const auto push = Protocol::GroupChatPush::fromJson(msg.data))
            receive(ContactType::Group, push->group_id, fromPush(*push));
        break;
    case MessageType::Message_status:
        if (const auto status = Protocol::MessageStatus::fromJson(msg.data))
        {
            m_store.setState(int(ContactType::Friend), status->msg_id, status->state);
            emit stateChanged(status->msg_id, status->state);
        }
        break;
    default:
        break;
    }
}

void MessageService::receive(ContactType type, qint64 peer, LocalMessage message)
{
    message.is_self = message.sender_id == m_uid;
    if (message.is_self)
    {
        message.state = int(MessageState::Sent);
        if (type == ContactType::Friend || !message.request_id.isEmpty())
        {
            m_retry.finish(message.request_id);
            m_store.markSent(message.request_id, message.server_id, message.ts);
            emit sent(type, peer, message);
            return;
        }
    }

    // 私聊与群聊各自分配服务端 ID，去重时必须带上类型。
    if (message.server_id > 0 && m_store.hasServerMessage(int(type), message.server_id))
        return;

    bool cached;
    if (type == ContactType::Friend)
    {
        Protocol::FriendInfo profile;
        cached = m_store.userProfile(peer, profile);
        message.sender_name = profile.nickname.isEmpty() ? profile.account : profile.nickname;
        message.sender_avatar = profile.avatar;
    }
    else
    {
        Protocol::GroupMemberInfo profile;
        cached = m_store.groupMemberProfile(peer, message.sender_id, profile);
        message.sender_name = profile.group_nickname.isEmpty() ? profile.nickname : profile.group_nickname;
        if (message.sender_name.isEmpty())
            message.sender_name = profile.account;
        message.sender_avatar = profile.avatar;
    }
    if (message.sender_name.isEmpty())
        message.sender_name = tr("用户 #%1").arg(message.sender_id);

    m_store.saveMessage(int(type), peer, message.is_self, message.body, message.ts,
                        message.server_id, message.sender_name, message.kind, message.state,
                        message.sender_id, message.sender_avatar);
    emit received(type, peer, message, !cached);
}

void MessageService::reportState(qint64 id, MessageState state)
{
    if (id <= 0)
        return;
    const Protocol::MessageStatus status{id, int(state)};
    emit sendRequested(MessageType::Message_status, status.toJson(), {});
}

void MessageService::reject(const QString &request, const QString &reason)
{
    if (m_retry.finish(request))
        fail(request, reason);
}

void MessageService::fail(const QString &request, const QString &reason)
{
    m_store.markFailed(request);
    emit failed(request, reason);
}
