// 单聊转发、状态回执和离线消息。
#include "messageservice.h"
#include "repositories/friendrepository.h"
#include "repositories/userrepository.h"
#include "messagestore.h"
#include "logger.h"
#include "servermetrics.h"

#include <QDateTime>

void MessageService::deliverOfflineMessages(QTcpSocket *sc, qint64 user_id)
{
    const QList<StoredMessage> pending = MessageStore::undelivered(user_id);
    if (pending.isEmpty())
        return;

    QList<qint64> sent;
    for (const StoredMessage &m : pending)
    {
        Protocol::SingleChatPush push;
        push.msg_id        = m.msg_id;
        push.from_id       = m.from_id;
        push.to_id         = m.to_id;
        push.text          = m.body;
        push.kind          = m.kind;
        push.ts            = m.created_at;
        push.offline       = true;      // 客户端可以据此区分“历史补发”

        Protocol::MessageData out;
        out.type = Protocol::MessageType::Single_chat;
        out.request_id = QStringLiteral("offline-%1").arg(m.msg_id);
        out.data = push.toJson();

        m_gateway.sendMessage(sc, out);
        sent.append(m.msg_id);
    }

    MessageStore::markDelivered(sent);
    LOG_DEBUG() << "给 user_id=" << user_id << " 补发了" << sent.size() << "条离线消息";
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

    qint64 msg_id = 0;
    const QString memo_key = msg.request_id.isEmpty()
                                 ? QString()
                                 : QStringLiteral("%1|%2").arg(me.m_user_id).arg(msg.request_id);

    // 客户端超时重试会复用 request_id：只落库一次，重复请求复用原 msg_id 和时间
    if (!memo_key.isEmpty())
    {
        const auto memo = m_single_request_memos.constFind(memo_key);
        if (memo != m_single_request_memos.constEnd())
        {
            msg_id = memo->msg_id;
            push.ts = memo->ts;
        }
    }

    if (msg_id <= 0)
    {
        push.ts = QDateTime::currentMSecsSinceEpoch();

        // 先落库：对方离线时这条就留在 messages 里（delivered = 0），等他上线补发
        msg_id = MessageStore::save(push.from_id, push.to_id, push.text, push.ts, req->kind);
        if (msg_id <= 0)
        {
            LOG_DEBUG() << "消息落库失败，放弃本次投递";
            return;
        }

        if (!memo_key.isEmpty())
            m_single_request_memos.insert(memo_key, RequestMemo{msg_id, push.ts,
                                                                 QDateTime::currentMSecsSinceEpoch()});
    }

    push.msg_id = msg_id;

    Protocol::MessageData out;
    out.type = Protocol::MessageType::Single_chat;
    out.request_id = msg.request_id;
    out.data = push.toJson();

    QTcpSocket *target = m_gateway.findSocketByUserId(req->to_id);
    if (target != nullptr)
    {
        m_gateway.sendMessage(target, out);
        MessageStore::markDelivered(msg_id);
    }
    else
    {
        LOG_DEBUG() << "目标用户不在线，消息已存为离线: " << req->to_id
                 << "(" << *targetAccount << ") msg_id =" << msg_id;
    }

    // 回执给发送方：自己发给自己时 target 就是 sc，上面已经发过了，不重复发
    if (target != sc)
        m_gateway.sendMessage(sc, out);
}

// 消息状态回执：客户端上报“已送达/已读”，服务端落库并转给原发送者
void MessageService::handleMessageStatusMsg(QTcpSocket *sc, const Protocol::MessageData &msg)
{
    auto st = Protocol::MessageStatus::fromJson(msg.data);
    if (!st)
    {
        LOG_DEBUG() << "消息状态格式非法";
        return;
    }

    MessageStore::markState(st->msg_id, st->state);

    // 找到原发送者，把状态转给他（让他更新气泡上的“已送达/已读”）
    const qint64 from_id = MessageStore::senderId(st->msg_id);

    if (from_id <= 0)
        return;

    QTcpSocket *sender_socket = m_gateway.findSocketByUserId(from_id);
    if (sender_socket == nullptr || sender_socket == sc)
        return;

    Protocol::MessageData out;
    out.type = Protocol::MessageType::Message_status;
    out.request_id = msg.request_id;
    out.data = st->toJson();
    m_gateway.sendMessage(sender_socket, out);
}
