// 单聊转发、状态回执和离线消息。
#include "messageservice.h"
#include "groupservice.h"
#include "repositories/groupmessagerepository.h"
#include "messagewriteerror.h"
#include "repositories/friendrepository.h"
#include "repositories/userrepository.h"
#include "messagestore.h"
#include "logger.h"
#include "servermetrics.h"

#include <QDateTime>

void MessageService::deliverOfflineMessages(QTcpSocket *sc, qint64 user_id)
{
    if (!m_gateway.connected(sc))
        return;
    auto &session = m_gateway.session(sc);
    session.directBatchEnd = session.receiptBatchEnd = 0;
    sendPendingBatch(sc, user_id);
    if (m_gateway.connected(sc))
        sendReceipts(sc, user_id);
}

void MessageService::sendReceipts(QTcpSocket *socket, qint64 userId)
{
    constexpr int limit = 100;
    const auto batch = MessageStore::receipts(userId, limit, m_gateway.session(socket).receiptBatchEnd);
    m_gateway.session(socket).receiptBatchEnd = batch.size() == limit ? batch.last().msg_id : 0;
    for (const auto &status : batch)
        m_gateway.sendMessage(socket, {Protocol::MessageType::Message_status, {}, status.toJson()});
}

void MessageService::sendPendingBatch(QTcpSocket *sc, qint64 user_id)
{
    constexpr int limit = 32;
    const auto pending = MessageStore::undelivered(user_id, limit, m_gateway.session(sc).directBatchEnd);
    m_gateway.session(sc).directBatchEnd = pending.size() == limit ? pending.last().msg_id : 0;
    for (const StoredMessage &m : pending)
    {
        Protocol::SingleChatPush push;
        push.msg_id        = m.msg_id;
        push.from_id       = m.from_id;
        push.to_id         = m.to_id;
        push.text          = m.body;
        push.kind          = m.kind;
        push.file_name     = m.file_name;
        push.file_size     = m.file_size;
        push.ts            = m.created_at;
        push.offline       = true;      // 客户端可以据此区分“历史补发”

        Protocol::MessageData out;
        out.type = Protocol::MessageType::Single_chat;
        out.request_id = QStringLiteral("offline-%1").arg(m.msg_id);
        out.data = push.toJson();

        m_gateway.sendMessage(sc, out);
    }
}

void MessageService::handleSingleChatMsg(QTcpSocket *sc, const Protocol::MessageData &msg)
{
    auto req = Protocol::SingleChatRequest::fromJson(msg.data);
    if (!req)
    {
        LOG_DEBUG() << "单聊消息格式非法";
        return;
    }

    // 发送者身份只认连接上记录的 user_id，客户端传什么都不算数
    const ClientInfo &me = m_gateway.session(sc);
    if (me.m_user_id == 0)
    {
        LOG_DEBUG() << "连接尚未登录，拒绝转发";
        return;
    }

    // 单聊权限由服务端好友关系决定，客户端本地缓存不参与鉴权
    if (req->to_id != me.m_user_id)
    {
        const auto blocked = FriendRepository::blocked(me.m_user_id, req->to_id);
        if (!blocked)
        {
            LOG_DEBUG() << "非好友单聊被拒绝 from =" << me.m_user_id << "to =" << req->to_id;
            Protocol::OperationResult denied;
            denied.ok = false;
            denied.message = QStringLiteral("消息发送失败，你还不是对方好友");
            Protocol::MessageData out;
            out.type = Protocol::MessageType::Operation_result;
            out.request_id = msg.request_id;
            out.data = denied.toJson();
            m_gateway.sendMessage(sc, out);
            return;
        }
        if (*blocked)
        {
            Protocol::OperationResult denied;
            denied.ok = false;
            denied.message = QStringLiteral("消息发送失败，你已拉黑对方");
            Protocol::MessageData out;
            out.type = Protocol::MessageType::Operation_result;
            out.request_id = msg.request_id;
            out.data = denied.toJson();
            m_gateway.sendMessage(sc, out);
            return;
        }

        if (FriendRepository::blocked(req->to_id, me.m_user_id).value_or(false))
        {
            Protocol::OperationResult denied;
            denied.ok = false;
            denied.message = QStringLiteral("消息发送失败，对方拒收消息");
            Protocol::MessageData out;
            out.type = Protocol::MessageType::Operation_result;
            out.request_id = msg.request_id;
            out.data = denied.toJson();
            m_gateway.sendMessage(sc, out);
            return;
        }
    }

    SqlScope sql_scope(QStringLiteral("chat.single"));

    // 查一下对方当前的账号，仅用于日志/展示
    const auto targetAccount = UserRepository::account(req->to_id);
    if (!targetAccount)
    {
        LOG_DEBUG() << "目标用户不存在: " << req->to_id;
        return;
    }

    // 转发时补上"发送者是谁 + 服务端时间"，接收方靠 id 而不是账号认人
    Protocol::SingleChatPush push;
    push.from_id = me.m_user_id;
    push.to_id = req->to_id;
    push.text = req->text;
    push.kind = req->kind;
    push.request_id = msg.request_id;
    push.file_name = req->file_name;
    push.file_size = req->file_size;
    const auto saved = MessageStore::saveOnce({
        push.from_id, push.to_id, push.text, push.kind, QDateTime::currentMSecsSinceEpoch(),
        msg.request_id, push.file_name, push.file_size});
    if (!saved.success())
        return reportMessageWriteError(m_gateway, sc, msg.request_id, saved.status);

    push.msg_id = saved.messageId;
    push.ts = saved.createdAt;

    Protocol::MessageData out;
    out.type = Protocol::MessageType::Single_chat;
    out.request_id = msg.request_id;
    out.data = push.toJson();

    QTcpSocket *target = m_gateway.findSocketByUserId(req->to_id);
    if (target != nullptr)
    {
        m_gateway.sendMessage(target, out);
    }
    else
    {
        LOG_DEBUG() << "目标用户不在线，消息已存为离线: " << req->to_id
                 << "(" << *targetAccount << ") msg_id =" << push.msg_id;
    }

    // 回执给发送方：自己发给自己时 target 就是 sc，上面已经发过了，不重复发
    if (target != sc)
        m_gateway.sendMessage(sc, out);
}

// 消息状态回执：客户端上报“已送达/已读”，服务端落库并转给原发送者
void MessageService::handleMessageStatusMsg(QTcpSocket *sc, const Protocol::MessageData &msg)
{
    const auto st = Protocol::MessageStatus::fromJson(msg.data);
    if (!st || st->sync || !m_gateway.connected(sc))
        return;
    const auto &session = m_gateway.session(sc);
    const auto uid = session.m_user_id;
    if (uid <= 0)
        return;

    if (st->group_id > 0)
    {
        if (!st->confirm && st->state == int(Protocol::MessageState::Delivered)
            && GroupMessageRepository::acknowledge(st->group_id, uid, st->msg_id)
            && session.groupBatchEnd == st->msg_id)
            GroupService::sendPendingBatch(m_gateway, sc, uid);
        return;
    }
    if (st->confirm)
    {
        if (MessageStore::confirmReceipt(uid, st->msg_id, st->state)
            && session.receiptBatchEnd == st->msg_id)
            sendReceipts(sc, uid);
        return;
    }

    int effective = 0;
    if (!MessageStore::acknowledge(uid, st->msg_id, st->state, &effective))
        return;
    const bool next = session.directBatchEnd == st->msg_id;
    const auto sender = MessageStore::senderId(st->msg_id);
    if (auto *socket = m_gateway.findSocketByUserId(sender))
    {
        auto status = *st;
        status.state = effective;
        status.sync = true;
        m_gateway.sendMessage(socket, {Protocol::MessageType::Message_status, {}, status.toJson()});
    }
    if (st->state == int(Protocol::MessageState::Read) && m_gateway.connected(sc))
    {
        auto confirmation = *st;
        confirmation.confirm = true;
        m_gateway.sendMessage(sc, {Protocol::MessageType::Message_status, {}, confirmation.toJson()});
    }
    if (next && m_gateway.connected(sc))
        sendPendingBatch(sc, uid);
}
