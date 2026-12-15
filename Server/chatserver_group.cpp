// 群聊核心：成员关系/群列表/成员详情、群消息、离线群消息。
#include "chatserver.h"
#include "logger.h"
#include "servermetrics.h"

#include <QDateTime>
#include <QRandomGenerator>

bool ChatServer::isGroupMember(qint64 group_id, qint64 user_id) const
{
    QSqlQuery q;
    q.prepare("SELECT 1 FROM group_members WHERE group_id = ? AND user_id = ?;");
    q.addBindValue(group_id);
    q.addBindValue(user_id);
    return q.exec() && q.next();
}

qint64 ChatServer::groupOwnerId(qint64 group_id) const
{
    QSqlQuery q;
    q.prepare("SELECT owner_id FROM groups WHERE group_id = ?;");
    q.addBindValue(group_id);
    if (q.exec() && q.next())
        return q.value(0).toLongLong();
    return 0;
}

int ChatServer::groupMemberCount(qint64 group_id) const
{
    QSqlQuery q;
    q.prepare("SELECT COUNT(*) FROM group_members WHERE group_id = ?;");
    q.addBindValue(group_id);
    if (q.exec() && q.next())
        return q.value(0).toInt();
    return 0;
}

// 群内展示名：群内昵称优先，没设过就用账号昵称
QString ChatServer::groupNickname(qint64 group_id, qint64 user_id) const
{
    QSqlQuery q;
    q.prepare("SELECT COALESCE(n.nickname, u.nickname) "
              "FROM users u LEFT JOIN group_member_nicknames n "
              "  ON n.group_id = ? AND n.user_id = u.user_id "
              "WHERE u.user_id = ?;");
    q.addBindValue(group_id);
    q.addBindValue(user_id);
    if (q.exec() && q.next())
        return q.value(0).toString();
    return QString();
}

// 群详情：群信息 + 成员（群主排第一，其余按入群时间）
bool ChatServer::buildGroupMemberList(qint64 group_id, Protocol::GroupMemberListResult &res)
{
    SqlScope sql_scope(QStringLiteral("group.member_list"));

    res = Protocol::GroupMemberListResult();
    res.group_id = group_id;

    QSqlQuery g;
    g.prepare("SELECT name, owner_id, profile_version, avatar FROM groups WHERE group_id = ?;");
    g.addBindValue(group_id);

    if (!g.exec() || !g.next())
    {
        LOG_DEBUG() << "查询群信息失败:" << g.lastError().text();
        return false;
    }

    res.group_name = g.value(0).toString();
    res.owner_id = g.value(1).toLongLong();
    res.profile_version = g.value(2).toInt();
    res.group_avatar = g.value(3).toString();

    QSqlQuery q;
    q.prepare("SELECT u.user_id, u.account, u.nickname, u.avatar, u.signature, "
              "       COALESCE(n.nickname, u.nickname) AS shown_name, "
              "       (u.user_id = g.owner_id) AS is_owner, m.joined_at "
              "FROM group_members m "
              "JOIN users u ON u.user_id = m.user_id "
              "JOIN groups g ON g.group_id = m.group_id "
              "LEFT JOIN group_member_nicknames n "
              "  ON n.group_id = m.group_id AND n.user_id = m.user_id "
              "WHERE m.group_id = ? "
              "ORDER BY (u.user_id = g.owner_id) DESC, m.joined_at, u.user_id;");
    q.addBindValue(group_id);

    if (!q.exec())
    {
        LOG_DEBUG() << "查询群成员失败:" << q.lastError().text();
        return false;
    }

    while (q.next())
    {
        Protocol::GroupMemberInfo m;
        m.user_id        = q.value(0).toLongLong();
        m.account        = q.value(1).toString();
        m.nickname       = q.value(2).toString();
        m.avatar         = q.value(3).toString();
        m.signature      = q.value(4).toString();
        m.online         = m_socket_by_user.contains(m.user_id);
        m.group_nickname = q.value(5).toString();
        m.is_owner       = q.value(6).toInt() != 0;
        m.joined_at      = q.value(7).toLongLong();
        res.members.append(m);
    }

    return true;
}

void ChatServer::sendGroupMemberList(QTcpSocket *sc, qint64 group_id)
{
    const qint64 me = m_clients[sc].m_user_id;
    Protocol::GroupMemberListResult res;

    if (me <= 0 || !isGroupMember(group_id, me))
    {
        res.group_id = group_id;
        res.ok = false;
        res.err = QStringLiteral("你不在这个群里");
    }
    else if (!buildGroupMemberList(group_id, res))
    {
        res.group_id = group_id;
        res.ok = false;
        res.err = QStringLiteral("服务端读取成员失败");
    }
    else
    {
        res.ok = true;
    }

    Protocol::MessageData out;
    out.type = Protocol::MessageType::Group_member_list_result;
    out.data = res.toJson();
    sendMessage(sc, out);
}

QList<qint64> ChatServer::groupMemberIds(qint64 group_id) const
{
    QList<qint64> ids;

    QSqlQuery q;
    q.prepare("SELECT user_id FROM group_members WHERE group_id = ?;");
    q.addBindValue(group_id);
    if (!q.exec())
    {
        LOG_DEBUG() << "查询群成员 id 失败:" << q.lastError().text();
        return ids;
    }

    while (q.next())
        ids.append(q.value(0).toLongLong());

    return ids;
}

// 群成员有变化（有人进群 / 改了群内昵称）时，给所有在线成员广播最新详情。
// 详情只查一次、只序列化一次，避免 O(成员数) 次数据库查询。
void ChatServer::bumpGroupProfileVersion(qint64 group_id)
{
    QSqlQuery q;
    q.prepare("UPDATE groups SET profile_version = profile_version + 1 WHERE group_id = ?;");
    q.addBindValue(group_id);
    if (!q.exec())
        LOG_WARNING() << "递增群资料版本失败 group =" << group_id << q.lastError().text();
}

void ChatServer::pushGroupMemberList(qint64 group_id)
{
    Protocol::GroupMemberListResult res;
    if (!buildGroupMemberList(group_id, res))
        return;

    res.ok = true;

    Protocol::MessageData out;
    out.type = Protocol::MessageType::Group_member_list_result;
    out.data = res.toJson();

    const QByteArray frame = Protocol::pack(out);
    for (const Protocol::GroupMemberInfo &m : res.members)
    {
        if (QTcpSocket *sc = findSocketByUserId(m.user_id))
            sendFrame(sc, frame);
    }
}

QHash<qint64, Protocol::GroupListResponse>
ChatServer::buildGroupLists(const QList<qint64> &user_ids)
{
    SqlScope sql_scope(QStringLiteral("group.list_batch"));

    QHash<qint64, Protocol::GroupListResponse> result;
    if (user_ids.isEmpty())
        return result;

    constexpr int kChunk = 400;

    for (int start = 0; start < user_ids.size(); start += kChunk)
    {
        const QList<qint64> part = user_ids.mid(start, kChunk);

        QStringList placeholders;
        for (int i = 0; i < part.size(); ++i)
            placeholders.append(QStringLiteral("?"));

        QSqlQuery q;
        q.prepare("SELECT gm.user_id, g.group_id, g.name, g.owner_id, g.profile_version, COUNT(m2.user_id), g.avatar "
                  "FROM group_members gm "
                  "JOIN groups g ON g.group_id = gm.group_id "
                  "LEFT JOIN group_members m2 ON m2.group_id = g.group_id "
                  "WHERE gm.user_id IN (" + placeholders.join(QLatin1Char(',')) + ") "
                  "GROUP BY gm.user_id, g.group_id "
                  "ORDER BY gm.user_id, g.group_id;");

        for (qint64 id : part)
            q.addBindValue(id);

        if (!q.exec())
        {
            LOG_DEBUG() << "批量查询群列表失败:" << q.lastError().text();
            continue;
        }

        while (q.next())
        {
            const qint64 user_id = q.value(0).toLongLong();

            Protocol::GroupInfo info;
            info.group_id     = q.value(1).toLongLong();
            info.name         = q.value(2).toString();
            info.owner_id     = q.value(3).toLongLong();
            info.profile_version = q.value(4).toInt();
            info.member_count = q.value(5).toInt();
            info.avatar = q.value(6).toString();

            result[user_id].groups.append(info);
        }
    }

    return result;
}

void ChatServer::sendGroupListResult(QTcpSocket *sc, const Protocol::GroupListResponse &list)
{
    Protocol::MessageData out;
    out.type = Protocol::MessageType::Group_list_result;
    out.data = list.toJson();
    sendMessage(sc, out);
}

// 成员数 / 群名变了：给所有在线成员推一份最新群列表（会话标题、群列表都靠它）。
// 所有成员的群列表只批量查一次，再按用户分别发送。
void ChatServer::pushGroupListToMembers(qint64 group_id)
{
    const QList<qint64> ids = groupMemberIds(group_id);
    if (ids.isEmpty())
        return;

    const QHash<qint64, Protocol::GroupListResponse> lists = buildGroupLists(ids);
    for (qint64 id : ids)
    {
        if (QTcpSocket *sc = findSocketByUserId(id))
            sendGroupListResult(sc, lists.value(id));
    }
}

// 群名改了：广播给所有在线成员（详情页标题跟着变）
void ChatServer::pushGroupRename(qint64 group_id, const QString &name, const QString &avatar)
{
    Protocol::GroupRenameResult res;
    res.ok = true;
    res.group_id = group_id;
    res.name = name;
    res.avatar = avatar;

    Protocol::MessageData out;
    out.type = Protocol::MessageType::Group_rename_result;
    out.data = res.toJson();

    const QByteArray frame = Protocol::pack(out);
    for (qint64 id : groupMemberIds(group_id))
    {
        if (QTcpSocket *sc = findSocketByUserId(id))
            sendFrame(sc, frame);
    }
}

void ChatServer::sendGroupList(QTcpSocket *sc)
{
    const qint64 me = m_clients[sc].m_user_id;
    if (me <= 0)
        return;

    const QHash<qint64, Protocol::GroupListResponse> lists = buildGroupLists({me});
    sendGroupListResult(sc, lists.value(me));
}






void ChatServer::handleGroupChatMsg(QTcpSocket *sc, const Protocol::MessageData &msg)
{
    SqlScope sql_scope(QStringLiteral("group.chat"));

    auto req = Protocol::GroupChatRequest::fromJson(msg.data);
    const ClientInfo &me = m_clients[sc];
    if (!req || me.m_user_id <= 0)
        return;

    if (!isGroupMember(req->group_id, me.m_user_id))
    {
        LOG_DEBUG() << "非群成员发群消息:" << me.m_user_id << "group" << req->group_id;
        return;
    }

    Protocol::GroupChatPush push;
    push.group_id      = req->group_id;
    push.from_id       = me.m_user_id;
    push.text          = req->text;
    push.kind          = req->kind;
    push.file_name     = req->file_name;
    push.file_size     = req->file_size;
    push.ts            = QDateTime::currentMSecsSinceEpoch();
    push.request_id    = msg.request_id;

    qint64 msg_id = 0;
    const QString memo_key = msg.request_id.isEmpty()
                                 ? QString()
                                 : QStringLiteral("%1|%2").arg(me.m_user_id).arg(msg.request_id);

    // 超时重试复用 request_id：不重复落库，只复用原消息再推送一次
    if (!memo_key.isEmpty())
    {
        const auto memo = m_group_request_memos.constFind(memo_key);
        if (memo != m_group_request_memos.constEnd())
        {
            msg_id = memo->msg_id;
            push.ts = memo->ts;
        }
    }

    // 先找出在线成员（反查表 O(1)），离线成员的游标不动
    QList<qint64> online_ids;
    QList<QTcpSocket *> recipients;

    {
        QSqlQuery members;
        members.prepare("SELECT user_id FROM group_members WHERE group_id = ?;");
        members.addBindValue(req->group_id);
        if (!members.exec())
        {
            LOG_DEBUG() << "查询群成员失败:" << members.lastError().text();
            return;
        }

        while (members.next())
        {
            const qint64 member_id = members.value(0).toLongLong();
            if (QTcpSocket *member_sc = findSocketByUserId(member_id))
            {
                online_ids.append(member_id);
                recipients.append(member_sc);
            }
        }
    }

    if (msg_id <= 0)
    {
        QSqlDatabase db = QSqlDatabase::database();
        db.transaction();

        QSqlQuery ins(db);
        ins.prepare("INSERT INTO group_messages(group_id, from_id, body, kind, created_at) "
                    "VALUES (?, ?, ?, ?, ?);");
        ins.addBindValue(req->group_id);
        ins.addBindValue(me.m_user_id);
        ins.addBindValue(req->text);
        ins.addBindValue(req->kind);
        ins.addBindValue(push.ts);

        if (!ins.exec())
        {
            LOG_DEBUG() << "群消息落库失败:" << ins.lastError().text();
            db.rollback();
            return;
        }
        msg_id = ins.lastInsertId().toLongLong();

        // 在线成员的游标用一条 UPDATE 批量推进，不再逐人写
        if (msg_id > 0 && !online_ids.isEmpty())
        {
            constexpr int kChunk = 400;

            for (int start = 0; start < online_ids.size(); start += kChunk)
            {
                const QList<qint64> part = online_ids.mid(start, kChunk);

                QStringList placeholders;
                for (int i = 0; i < part.size(); ++i)
                    placeholders.append(QStringLiteral("?"));

                QSqlQuery upd(db);
                upd.prepare("UPDATE group_members SET last_msg_id = ? "
                            "WHERE group_id = ? AND last_msg_id < ? "
                            "AND user_id IN (" + placeholders.join(QLatin1Char(',')) + ");");
                upd.addBindValue(msg_id);
                upd.addBindValue(req->group_id);
                upd.addBindValue(msg_id);
                for (qint64 id : part)
                    upd.addBindValue(id);

                if (!upd.exec())
                    LOG_DEBUG() << "批量更新群游标失败:" << upd.lastError().text();
            }
        }

        if (!db.commit())
        {
            LOG_DEBUG() << "群消息事务提交失败:" << db.lastError().text();
            db.rollback();
            return;
        }

        if (!memo_key.isEmpty())
            m_group_request_memos.insert(memo_key, RequestMemo{msg_id, push.ts,
                                                                QDateTime::currentMSecsSinceEpoch()});
    }

    push.msg_id = msg_id;

    Protocol::MessageData out;
    out.type = Protocol::MessageType::Group_chat;
    out.data = push.toJson();

    const QByteArray frame = Protocol::pack(out);
    if (frame.isEmpty())
        return;

    // 同一份序列化结果发给所有在线成员
    for (QTcpSocket *member_sc : recipients)
        sendFrame(member_sc, frame);
}

void ChatServer::handleGroupMemberListMsg(QTcpSocket *sc, const Protocol::MessageData &msg)
{
    auto req = Protocol::GroupMemberListRequest::fromJson(msg.data);
    if (!req)
        return;

    sendGroupMemberList(sc, req->group_id);
}




void ChatServer::deliverOfflineGroupMessages(QTcpSocket *sc, qint64 user_id)
{
    // 1) 我加入的群 + 各自的游标
    QSqlQuery groups;
    groups.prepare("SELECT group_id, last_msg_id FROM group_members WHERE user_id = ?;");
    groups.addBindValue(user_id);
    if (!groups.exec())
    {
        LOG_DEBUG() << "查询我的群失败:" << groups.lastError().text();
        return;
    }

    struct GroupCursor { qint64 group_id; qint64 last_msg_id; };
    QList<GroupCursor> list;
    while (groups.next())
        list.append({groups.value(0).toLongLong(), groups.value(1).toLongLong()});

    int total = 0;

    for (const GroupCursor &g : list)
    {
        qint64 last = g.last_msg_id;

        // 分批取，避免一次把几万条都读进内存
        for (int guard = 0; guard < 1000; ++guard)
        {
            QSqlQuery q;
            q.prepare("SELECT gm.msg_id, gm.from_id, gm.body, gm.created_at, gm.kind "
                      "FROM group_messages gm "
                      "WHERE gm.group_id = ? AND gm.msg_id > ? "
                      "ORDER BY gm.msg_id LIMIT 200;");
            q.addBindValue(g.group_id);
            q.addBindValue(last);
            if (!q.exec())
            {
                LOG_DEBUG() << "查询离线群消息失败:" << q.lastError().text();
                break;
            }

            qint64 max_id = last;
            int in_batch = 0;

            while (q.next())
            {
                Protocol::GroupChatPush push;
                push.group_id      = g.group_id;
                push.msg_id        = q.value(0).toLongLong();
                push.from_id       = q.value(1).toLongLong();
                push.text          = q.value(2).toString();
                push.ts            = q.value(3).toLongLong();
                push.kind          = q.value(4).toInt();

                Protocol::MessageData out;
                out.type = Protocol::MessageType::Group_chat;
                out.data = push.toJson();
                sendMessage(sc, out);

                if (push.msg_id > max_id)
                    max_id = push.msg_id;

                ++in_batch;
                ++total;
            }

            if (in_batch == 0)
                break;

            // 这一批都发出去了才推进游标：中途断线最多重发一批，客户端按 (peer_type, server_id) 去重
            QSqlQuery upd;
            upd.prepare("UPDATE group_members SET last_msg_id = ? "
                        "WHERE group_id = ? AND user_id = ? AND last_msg_id < ?;");
            upd.addBindValue(max_id);
            upd.addBindValue(g.group_id);
            upd.addBindValue(user_id);
            upd.addBindValue(max_id);
            upd.exec();

            last = max_id;
        }
    }

    if (total > 0)
        LOG_DEBUG() << "给 user_id=" << user_id << "补发了" << total << "条群消息";
}


