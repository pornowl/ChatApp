// 好友与单聊：好友列表/搜索/申请、单聊转发、离线消息补发。
#include "chatserver.h"
#include "messagestore.h"
#include "logger.h"
#include "servermetrics.h"

#include <QDateTime>

void ChatServer::deliverPendingFriendRequests(QTcpSocket *sc, qint64 user_id)
{
    QSqlQuery q;
    q.prepare("SELECT fr.from_id, u.account, u.nickname, fr.message, fr.created_at "
              "FROM friend_requests fr JOIN users u ON u.user_id = fr.from_id "
              "WHERE fr.to_id = ? AND fr.status = 0 "
              "ORDER BY fr.created_at DESC, fr.req_id DESC;");
    q.addBindValue(user_id);
    if (!q.exec())
    {
        LOG_DEBUG() << "查询待处理好友申请失败:" << q.lastError().text();
        return;
    }

    int count = 0;
    while (q.next())
    {
        Protocol::FriendRequestPush push;
        push.from_id       = q.value(0).toLongLong();
        push.from_account  = q.value(1).toString();
        push.from_nickname = q.value(2).toString();
        push.message       = q.value(3).toString();
        push.ts            = q.value(4).toLongLong();

        Protocol::MessageData out;
        out.type = Protocol::MessageType::Friend_request_push;
        out.data = push.toJson();
        sendMessage(sc, out);
        ++count;
    }

    if (count > 0)
        LOG_DEBUG() << "给 user_id=" << user_id << "补推了" << count << "条好友申请";
}

void ChatServer::deliverOfflineMessages(QTcpSocket *sc, qint64 user_id)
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

        sendMessage(sc, out);
        sent.append(m.msg_id);
    }

    MessageStore::markDelivered(sent);
    LOG_DEBUG() << "给 user_id=" << user_id << " 补发了" << sent.size() << "条离线消息";
}

void ChatServer::handleSingleChatMsg(QTcpSocket *sc, const Protocol::MessageData &msg)
{
    auto req = Protocol::SingleChatRequest::fromJson(msg.data);
    if (!req)
    {
        LOG_DEBUG() << "单聊消息格式非法";
        return;
    }

    // 发送者身份只认连接上记录的 user_id，客户端传什么都不算数
    const ClientInfo &me = m_clients[sc];
    if (me.m_user_id == 0)
    {
        LOG_DEBUG() << "连接尚未登录，拒绝转发";
        return;
    }

    // 单聊权限由服务端好友关系决定，客户端本地缓存不参与鉴权
    if (req->to_id != me.m_user_id)
    {
        QSqlQuery friend_check;
        friend_check.prepare("SELECT blocked FROM friends WHERE user_id = ? AND friend_id = ? LIMIT 1;");
        friend_check.addBindValue(me.m_user_id);
        friend_check.addBindValue(req->to_id);
        if (!friend_check.exec() || !friend_check.next())
        {
            LOG_DEBUG() << "非好友单聊被拒绝 from =" << me.m_user_id << "to =" << req->to_id;
            Protocol::OperationResult denied;
            denied.ok = false;
            denied.message = QStringLiteral("消息发送失败，你还不是对方好友");
            Protocol::MessageData out;
            out.type = Protocol::MessageType::Operation_result;
            out.request_id = msg.request_id;
            out.data = denied.toJson();
            sendMessage(sc, out);
            return;
        }
        if (friend_check.value(0).toInt() != 0)
        {
            Protocol::OperationResult denied;
            denied.ok = false;
            denied.message = QStringLiteral("消息发送失败，你已拉黑对方");
            Protocol::MessageData out;
            out.type = Protocol::MessageType::Operation_result;
            out.request_id = msg.request_id;
            out.data = denied.toJson();
            sendMessage(sc, out);
            return;
        }

        QSqlQuery reverse_check;
        reverse_check.prepare("SELECT blocked FROM friends WHERE user_id = ? AND friend_id = ? LIMIT 1;");
        reverse_check.addBindValue(req->to_id);
        reverse_check.addBindValue(me.m_user_id);
        if (reverse_check.exec() && reverse_check.next()
            && reverse_check.value(0).toInt() != 0)
        {
            Protocol::OperationResult denied;
            denied.ok = false;
            denied.message = QStringLiteral("消息发送失败，对方拒收消息");
            Protocol::MessageData out;
            out.type = Protocol::MessageType::Operation_result;
            out.request_id = msg.request_id;
            out.data = denied.toJson();
            sendMessage(sc, out);
            return;
        }
    }

    SqlScope sql_scope(QStringLiteral("chat.single"));

    // 查一下对方当前的账号，仅用于日志/展示
    QString to_account;
    QSqlQuery q;
    q.prepare("SELECT account FROM users WHERE user_id = ?;");
    q.addBindValue(req->to_id);
    if (q.exec() && q.next())
        to_account = q.value(0).toString();
    else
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

    QTcpSocket *target = findSocketByUserId(req->to_id);
    if (target != nullptr)
    {
        sendMessage(target, out);
        MessageStore::markDelivered(msg_id);
    }
    else
    {
        LOG_DEBUG() << "目标用户不在线，消息已存为离线: " << req->to_id
                 << "(" << to_account << ") msg_id =" << msg_id;
    }

    // 回执给发送方：自己发给自己时 target 就是 sc，上面已经发过了，不重复发
    if (target != sc)
        sendMessage(sc, out);
}

// 消息状态回执：客户端上报“已送达/已读”，服务端落库并转给原发送者
void ChatServer::handleMessageStatusMsg(QTcpSocket *sc, const Protocol::MessageData &msg)
{
    auto st = Protocol::MessageStatus::fromJson(msg.data);
    if (!st)
    {
        LOG_DEBUG() << "消息状态格式非法";
        return;
    }

    MessageStore::markState(st->msg_id, st->state);

    // 找到原发送者，把状态转给他（让他更新气泡上的“已送达/已读”）
    qint64 from_id = 0;
    QSqlQuery q;
    q.prepare("SELECT from_id FROM messages WHERE msg_id = ?;");
    q.addBindValue(st->msg_id);
    if (q.exec() && q.next())
        from_id = q.value(0).toLongLong();

    if (from_id <= 0)
        return;

    QTcpSocket *sender_socket = findSocketByUserId(from_id);
    if (sender_socket == nullptr || sender_socket == sc)
        return;

    Protocol::MessageData out;
    out.type = Protocol::MessageType::Message_status;
    out.request_id = msg.request_id;
    out.data = st->toJson();
    sendMessage(sender_socket, out);
}

void ChatServer::handleFriendListMsg(QTcpSocket *sc, const Protocol::MessageData &msg)
{
    Q_UNUSED(msg);
    sendFriendList(sc);
}

void ChatServer::sendFriendList(QTcpSocket *sc)
{
    const qint64 user_id = m_clients[sc].m_user_id;
    if (user_id == 0)
    {
        LOG_DEBUG() << "未登录的连接请求好友列表";
        return;
    }

    QSqlQuery q;
    q.prepare("SELECT users.user_id, users.account, users.nickname, users.avatar, "
              "       users.signature, friends.remark, friends.muted, friends.blocked "
              "FROM friends JOIN users "
              "ON users.user_id = friends.friend_id "
              "WHERE friends.user_id = ?;");
    q.addBindValue(user_id);

    if (!q.exec())
    {
        LOG_DEBUG() << "好友列表查询失败: " << q.lastError().text();
        return;
    }

    Protocol::FriendListResponse friend_list;
    while (q.next())
    {
        Protocol::FriendInfo info;
        info.id = q.value(0).toLongLong();
        info.account = q.value(1).toString();
        info.nickname = q.value(2).toString();
        info.avatar = q.value(3).toString();
        info.signature = q.value(4).toString();
        info.remark = q.value(5).toString();
        info.muted = q.value(6).toInt() != 0;
        info.blocked = q.value(7).toInt() != 0;
        info.online = m_socket_by_user.contains(info.id);
        friend_list.friends.append(info);
    }

    Protocol::MessageData send_data;
    send_data.type = Protocol::MessageType::Friend_list;
    send_data.data = friend_list.toJson();

    sendMessage(sc, send_data);
}

void ChatServer::handleFriendSearchMsg(QTcpSocket *sc, const Protocol::MessageData &msg)
{
    SqlScope sql_scope(QStringLiteral("friend.search"));

    const qint64 me = m_clients[sc].m_user_id;
    Protocol::FriendSearchResult result;

    auto req = Protocol::FriendSearchRequest::fromJson(msg.data);
    const QString keyword = req ? req->keyword.trimmed() : QString();

    if (me > 0 && !keyword.isEmpty())
    {
        QSqlQuery q;
        q.prepare("SELECT user_id, account, nickname, avatar, signature FROM users "
                  "WHERE account = ? COLLATE NOCASE LIMIT 1;");
        q.addBindValue(keyword);

        if (q.exec())
        {
            while (q.next())
            {
                Protocol::FriendCandidate c;
                c.id       = q.value(0).toLongLong();
                c.account  = q.value(1).toString();
                c.nickname = q.value(2).toString();
                c.avatar   = q.value(3).toString();
                c.signature = q.value(4).toString();
                result.users.append(c);
            }
        }
        else
        {
            LOG_DEBUG() << "搜索失败:" << q.lastError().text();
        }
    }

    // 标注“已经是好友”和“已申请、待处理”
    QSqlQuery is_friend;
    is_friend.prepare("SELECT 1 FROM friends WHERE user_id = ? AND friend_id = ?;");
    QSqlQuery is_pending;
    is_pending.prepare("SELECT 1 FROM friend_requests "
                       "WHERE from_id = ? AND to_id = ? AND status = 0;");

    for (Protocol::FriendCandidate &c : result.users)
    {
        is_friend.bindValue(0, me);
        is_friend.bindValue(1, c.id);
        c.is_friend = (c.id == me) || (is_friend.exec() && is_friend.next());

        is_pending.bindValue(0, me);
        is_pending.bindValue(1, c.id);
        c.requested = is_pending.exec() && is_pending.next();
    }

    Protocol::MessageData out;
    out.type = Protocol::MessageType::Friend_search_result;
    out.request_id = msg.request_id;
    out.data = result.toJson();
    sendMessage(sc, out);
}

void ChatServer::handleFriendRequestMsg(QTcpSocket *sc, const Protocol::MessageData &msg)
{
    auto req = Protocol::FriendRequestMsg::fromJson(msg.data);
    Protocol::OperationResult res;
    const ClientInfo &me = m_clients[sc];

    QString target_account;
    QString target_nickname;

    if (!req || me.m_user_id <= 0)
    {
        res.ok = false;
        res.message = QStringLiteral("请求格式非法");
    }
    else if (req->to_id == me.m_user_id)
    {
        res.ok = false;
        res.message = QStringLiteral("不能添加自己为好友");
    }
    else
    {
        QSqlQuery u;
        u.prepare("SELECT account, nickname FROM users WHERE user_id = ?;");
        u.addBindValue(req->to_id);
        if (!u.exec() || !u.next())
        {
            res.ok = false;
            res.message = QStringLiteral("账号不存在");
        }
        else
        {
            target_account = u.value(0).toString();
            target_nickname = u.value(1).toString();

            QSqlQuery f;
            f.prepare("SELECT 1 FROM friends WHERE user_id = ? AND friend_id = ?;");
            f.addBindValue(me.m_user_id);
            f.addBindValue(req->to_id);
            const bool already_friend = f.exec() && f.next();

            QSqlQuery p;
            p.prepare("SELECT 1 FROM friend_requests WHERE from_id = ? AND to_id = ? AND status = 0;");
            p.addBindValue(me.m_user_id);
            p.addBindValue(req->to_id);
            const bool pending = p.exec() && p.next();

            if (already_friend)
            {
                res.ok = false;
                res.message = QStringLiteral("你们已经是好友了");
            }
            else if (pending)
            {
                res.ok = false;
                res.message = QStringLiteral("已经发过申请，等待对方处理");
            }
            else
            {
                const qint64 now = QDateTime::currentMSecsSinceEpoch();
                QSqlQuery ins;
                ins.prepare("INSERT INTO friend_requests(from_id, to_id, created_at, status, message) "
                            "VALUES (?, ?, ?, 0, ?);");
                ins.addBindValue(me.m_user_id);
                ins.addBindValue(req->to_id);
                ins.addBindValue(now);
                ins.addBindValue(req->message);

                if (!ins.exec())
                {
                    LOG_DEBUG() << "写入好友申请失败:" << ins.lastError().text();
                    res.ok = false;
                    res.message = QStringLiteral("服务端保存申请失败");
                }
                else
                {
                    res.ok = true;
                    res.message = QStringLiteral("好友申请已发送");

                    // 对方在线就立刻推给他
                    if (QTcpSocket *target = findSocketByUserId(req->to_id))
                    {
                        Protocol::FriendRequestPush push;
                        push.from_id = me.m_user_id;
                        push.from_account = me.m_account;
                        push.from_nickname = me.m_nickname;
                        push.message = req->message;
                        push.ts = now;

                        Protocol::MessageData out;
                        out.type = Protocol::MessageType::Friend_request_push;
                        out.data = push.toJson();
                        sendMessage(target, out);
                    }
                }
            }
        }
    }

    Protocol::MessageData out;
    out.type = Protocol::MessageType::Operation_result;
    out.request_id = msg.request_id;
    out.data = res.toJson();
    sendMessage(sc, out);
}

// 拉取待处理的好友申请（打开“好友申请”页时用；登录时另外会主动补推一次）
void ChatServer::handleFriendRequestListMsg(QTcpSocket *sc, const Protocol::MessageData &msg)
{
    const qint64 me = m_clients[sc].m_user_id;
    if (me <= 0)
        return;

    QSqlQuery q;
    q.prepare("SELECT fr.from_id, u.account, u.nickname, fr.message, fr.created_at "
              "FROM friend_requests fr JOIN users u ON u.user_id = fr.from_id "
              "WHERE fr.to_id = ? AND fr.status = 0 "
              "ORDER BY fr.created_at DESC, fr.req_id DESC;");
    q.addBindValue(me);

    Protocol::FriendRequestList list;
    if (q.exec())
    {
        while (q.next())
        {
            Protocol::FriendRequestPush push;
            push.from_id       = q.value(0).toLongLong();
            push.from_account  = q.value(1).toString();
            push.from_nickname = q.value(2).toString();
            push.message       = q.value(3).toString();
            push.ts            = q.value(4).toLongLong();
            list.requests.append(push);
        }
    }
    else
    {
        LOG_DEBUG() << "查询待处理申请失败:" << q.lastError().text();
    }

    Protocol::MessageData out;
    out.type = Protocol::MessageType::Friend_request_list_result;
    out.request_id = msg.request_id;
    out.data = list.toJson();
    sendMessage(sc, out);
}

void ChatServer::handleFriendRequestReplyMsg(QTcpSocket *sc, const Protocol::MessageData &msg)
{
    auto reply = Protocol::FriendRequestReply::fromJson(msg.data);
    const ClientInfo &me = m_clients[sc];
    if (!reply || me.m_user_id <= 0)
        return;

    // 只处理仍处于待处理状态的申请
    QSqlQuery upd;
    upd.prepare("UPDATE friend_requests SET status = ? "
                "WHERE from_id = ? AND to_id = ? AND status = 0;");
    upd.addBindValue(reply->accept ? 1 : 2);
    upd.addBindValue(reply->from_id);
    upd.addBindValue(me.m_user_id);
    if (!upd.exec())
    {
        LOG_DEBUG() << "更新好友申请状态失败:" << upd.lastError().text();
        return;
    }

    if (reply->accept)
    {
        // 对方可能也正在申请我（两边都点了申请）：把反向那条也一起结掉，
        // 否则它会永远挂在对方的待处理列表里
        QSqlQuery rev;
        rev.prepare("UPDATE friend_requests SET status = 1 "
                    "WHERE from_id = ? AND to_id = ? AND status = 0;");
        rev.addBindValue(me.m_user_id);
        rev.addBindValue(reply->from_id);
        if (!rev.exec())
            LOG_DEBUG() << "清理反向申请失败:" << rev.lastError().text();

        // 双向加好友
        QSqlQuery add;
        add.prepare("INSERT OR IGNORE INTO friends(user_id, friend_id) VALUES (?, ?);");
        add.addBindValue(me.m_user_id);
        add.addBindValue(reply->from_id);
        add.exec();

        add.addBindValue(reply->from_id);
        add.addBindValue(me.m_user_id);
        if (!add.exec())
        {
            LOG_DEBUG() << "建立好友关系失败:" << add.lastError().text();
            return;
        }

        // 两边都刷新好友列表
        sendFriendList(sc);
        if (QTcpSocket *peer = findSocketByUserId(reply->from_id))
            sendFriendList(peer);
    }

    // 给申请者一个结果提示
    if (QTcpSocket *peer = findSocketByUserId(reply->from_id))
    {
        Protocol::OperationResult res;
        res.ok = reply->accept;
        res.message = reply->accept
                          ? QStringLiteral("%1 同意了好友申请").arg(me.m_nickname)
                          : QStringLiteral("%1 拒绝了好友申请").arg(me.m_nickname);

        Protocol::MessageData out;
        out.type = Protocol::MessageType::Operation_result;
        out.data = res.toJson();
        sendMessage(peer, out);
    }
}

void ChatServer::handleFriendDeleteMsg(QTcpSocket *sc, const Protocol::MessageData &msg)
{
    auto req = Protocol::FriendDeleteRequest::fromJson(msg.data);
    const ClientInfo &me = m_clients[sc];

    Protocol::FriendDeleteResult res;
    res.to_id = req ? req->to_id : 0;

    if (!req)
    {
        res.err = QStringLiteral("请求格式错误");
    }
    else if (me.m_user_id <= 0)
    {
        res.err = QStringLiteral("未登录");
    }
    else if (req->to_id <= 0 || req->to_id == me.m_user_id)
    {
        res.err = QStringLiteral("好友不存在");
    }
    else
    {
        SqlScope sql_scope(QStringLiteral("friend.delete"));

        QSqlQuery check;
        check.prepare("SELECT 1 FROM friends WHERE user_id = ? AND friend_id = ? LIMIT 1;");
        check.addBindValue(me.m_user_id);
        check.addBindValue(req->to_id);

        if (!check.exec() || !check.next())
        {
            res.err = QStringLiteral("你们还不是好友");
        }
        else
        {
            QSqlQuery del;
            del.prepare("DELETE FROM friends "
                        "WHERE (user_id = ? AND friend_id = ?) "
                        "   OR (user_id = ? AND friend_id = ?);");
            del.addBindValue(me.m_user_id);
            del.addBindValue(req->to_id);
            del.addBindValue(req->to_id);
            del.addBindValue(me.m_user_id);

            if (del.exec())
                res.ok = true;
            else
                res.err = QStringLiteral("删除好友失败，请稍后重试");
        }
    }

    Protocol::MessageData out;
    out.type = Protocol::MessageType::Friend_delete_result;
    out.request_id = msg.request_id;
    out.data = res.toJson();
    sendMessage(sc, out);
}

void ChatServer::handleFriendProfileMsg(QTcpSocket *sc, const Protocol::MessageData &msg)
{
    auto req = Protocol::FriendProfileRequest::fromJson(msg.data);
    const ClientInfo &me = m_clients[sc];

    Protocol::FriendProfileResult res;

    if (!req)
    {
        res.err = QStringLiteral("请求格式错误");
    }
    else if (me.m_user_id <= 0)
    {
        res.err = QStringLiteral("未登录");
    }
    else
    {
        res.uid = req->uid;
        SqlScope sql_scope(QStringLiteral("friend.profile"));

        QSqlQuery q;
        q.prepare("SELECT u.user_id, u.account, u.nickname, u.avatar, u.signature, "
                  "       f.remark, f.muted, f.blocked "
                  "FROM friends f JOIN users u ON u.user_id = f.friend_id "
                  "WHERE f.user_id = ? AND f.friend_id = ?;");
        q.addBindValue(me.m_user_id);
        q.addBindValue(req->uid);

        if (q.exec() && q.next())
        {
            res.ok = true;
            res.profile.id = q.value(0).toLongLong();
            res.profile.account = q.value(1).toString();
            res.profile.nickname = q.value(2).toString();
            res.profile.avatar = q.value(3).toString();
            res.profile.signature = q.value(4).toString();
            res.profile.remark = q.value(5).toString();
            res.profile.muted = q.value(6).toInt() != 0;
            res.profile.blocked = q.value(7).toInt() != 0;
            res.profile.online = m_socket_by_user.contains(res.profile.id);
        }
        else
        {
            res.err = QStringLiteral("好友资料不存在");
        }
    }

    Protocol::MessageData out;
    out.type = Protocol::MessageType::Friend_profile_result;
    out.request_id = msg.request_id;
    out.data = res.toJson();
    sendMessage(sc, out);
}
