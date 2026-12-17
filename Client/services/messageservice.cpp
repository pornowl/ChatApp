#include "messageservice.h"
#include "messagestatemachine.h"

#include <QDateTime>
#include <QUuid>

using Protocol::MessageState;
using Protocol::MessageType;

MessageService::MessageService(qint64 uid, LocalStore &store, int retry_ms)
    : m_uid(uid), m_messageRepo(store.messageRepo),
      m_friendRepo(store.friendRepo),
      m_groupRepo(store.groupRepo), m_retry(nullptr, retry_ms)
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

    if (!m_messageRepo.save(int(type), peer, out))
        return emit storageError(tr("本地消息保存失败，消息未发送"));
    // 先让界面绑定 request_id，再发起网络请求。
    emit outgoingReady(out);
    if (loopback)
    {
        out.is_self = false;
        out.state = 0;
        if (!m_messageRepo.saveMessage(int(type), peer, false, body, out.ts, 0, {}, kind))
            return emit storageError(tr("本地回显保存失败"));
        emit received(type, peer, out, false);
        return;
    }

    if (!m_paused)
        transmit(type, peer, out);
}

void MessageService::pause()
{
    m_paused = true;
    m_retry.pause();
}

void MessageService::recover()
{
    m_paused = false;
    // 只重建发送任务，沿用原始请求 ID，不创建新消息或气泡。
    for (const auto &row : m_messageRepo.pendingOutgoing())
        transmit(static_cast<ContactType>(row.type), row.peer, row.message);
    for (const auto id : m_messageRepo.pendingReads())
        reportState(id, MessageState::Read);
}

void MessageService::transmit(ContactType type, qint64 peer, const LocalMessage &out)
{
    if (type == ContactType::Group)
    {
        Protocol::GroupChatRequest req{peer, out.body, out.kind};
        m_retry.send(MessageType::Group_chat, req.toJson(), out.request_id);
    }
    else
    {
        Protocol::SingleChatRequest req{peer, out.body, out.kind};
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
            receive(ContactType::Group, push->group_id, fromPush(*push), push->ack_required);
        break;
    case MessageType::Message_status:
        if (const auto status = Protocol::MessageStatus::fromJson(msg.data))
            applyStatus(*status);
        break;
    default:
        break;
    }
}

void MessageService::applyStatus(Protocol::MessageStatus status)
{
    if (status.group_id != 0)
        return;
    const auto id = status.msg_id;
    if (status.confirm)
    {
        if (status.state == MessageStateMachine::Read)
            m_messageRepo.confirmRead(id);
        return;
    }

    const auto current = m_messageRepo.storedState(0, id, true);
    if (!current)
    {
        // 对方回执可能先于本机的发送回显。未持久化前不向服务端确认。
        auto &pending = m_earlyStatus[id];
        status.sync |= pending.sync;
        status.state = qMax(status.state, pending.state);
        pending = status;
        return;
    }
    if (MessageStateMachine::canTransition(*current, status.state))
    {
        if (!m_messageRepo.setState(0, id, status.state))
            return emit storageError(tr("消息状态保存失败"));
        emit stateChanged(id, status.state);
    }
    if (status.sync)
    {
        status.sync = false;
        status.confirm = true;
        emit sendRequested(MessageType::Message_status, status.toJson(), {});
    }
}

void MessageService::acknowledgeGroup(qint64 group, qint64 id)
{
    const Protocol::MessageStatus ack{id, MessageStateMachine::Delivered, group};
    emit sendRequested(MessageType::Message_status, ack.toJson(), {});
}

void MessageService::receive(ContactType type, qint64 peer, LocalMessage message, bool groupAck)
{
    const auto id = message.server_id;
    if (id <= 0 || peer <= 0)
        return;
    message.is_self = message.sender_id == m_uid;
    const bool group = type == ContactType::Group;
    const auto stored = m_messageRepo.storedState(int(type), id, message.is_self);
    if (stored)
    {
        // 上一次 ACK 可能丢失。重复投递只重发确认，不追加气泡和未读数。
        if (groupAck)
            acknowledgeGroup(peer, id);
        else if (!group && !message.is_self)
            reportState(id, *stored == MessageStateMachine::Read ? MessageState::Read : MessageState::Delivered);
        return;
    }

    message.state = message.is_self ? MessageStateMachine::Sent : MessageStateMachine::Delivered;
    if (message.is_self && !message.request_id.isEmpty())
    {
        if (m_messageRepo.markSent(message.request_id, id, message.ts))
        {
            m_retry.finish(message.request_id);
            emit sent(type, peer, message);
            if (groupAck)
                acknowledgeGroup(peer, id);
            if (!group && m_earlyStatus.contains(id))
                applyStatus(m_earlyStatus.take(id));
            return;
        }
        if (!groupAck || m_messageRepo.hasRequest(message.request_id))
            return;
        // 群离线消息可能来自本人另一台设备，当前设备没有对应的待发送行。
    }

    bool cached;
    if (type == ContactType::Friend)
    {
        Protocol::FriendInfo profile;
        cached = m_friendRepo.userProfile(peer, profile);
        message.sender_name = profile.nickname.isEmpty() ? profile.account : profile.nickname;
        message.sender_avatar = profile.avatar;
    }
    else
    {
        Protocol::GroupMemberInfo profile;
        cached = m_groupRepo.groupMemberProfile(peer, message.sender_id, profile);
        message.sender_name = profile.group_nickname.isEmpty() ? profile.nickname : profile.group_nickname;
        if (message.sender_name.isEmpty())
            message.sender_name = profile.account;
        message.sender_avatar = profile.avatar;
    }
    if (message.sender_name.isEmpty())
        message.sender_name = tr("用户 #%1").arg(message.sender_id);

    if (!m_messageRepo.save(int(type), peer, message))
        return emit storageError(tr("接收消息保存失败，重连后将重新补发"));
    emit received(type, peer, message, !cached);
    if (groupAck)
        acknowledgeGroup(peer, id);
    // 当前会话可见时 Presenter 已同步上报已读，无需再发已送达。
    else if (!group && !message.is_self
             && m_messageRepo.storedState(0, id, false) == MessageStateMachine::Delivered)
        reportState(id, MessageState::Delivered);
}

void MessageService::reportState(qint64 id, MessageState state)
{
    if (id <= 0)
        return;
    const auto current = m_messageRepo.storedState(0, id, false);
    if (!current)
        return;
    const auto next = qMax(int(state), *current);
    if (next > *current && !m_messageRepo.setState(0, id, next))
        return emit storageError(tr("阅读进度保存失败"));
    if (m_paused)
        return;
    const Protocol::MessageStatus status{id, next};
    emit sendRequested(MessageType::Message_status, status.toJson(), {});
}

void MessageService::reject(const QString &request, const QString &reason)
{
    if (m_retry.finish(request))
        fail(request, reason);
}

void MessageService::fail(const QString &request, const QString &reason)
{
    if (m_messageRepo.markFailed(request))
        emit failed(request, reason);
}
