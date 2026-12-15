// 群管理：创建/搜索/申请/审批、邀请、改名、群昵称设置。
#include "chatserver.h"
#include "group_rules.h"
#include "logger.h"
#include "servermetrics.h"

#include <QDateTime>
#include <QRandomGenerator>

void ChatServer::handleGroupCreateMsg(QTcpSocket *sc, const Protocol::MessageData &msg)
{
    auto req = Protocol::GroupCreateRequest::fromJson(msg.data);
    const ClientInfo &me = m_clients[sc];
    Protocol::GroupCreateResult res;

    const QString name = req ? req->name.trimmed() : QString();
    const QString avatar = req ? req->avatar : QString();

    if (me.m_user_id <= 0)
    {
        res.ok = false;
        res.err = QStringLiteral("未登录");
    }
    else if (name.isEmpty())
    {
        res.ok = false;
        res.err = QStringLiteral("群名称不能为空");
    }
    else if (name.size() > 20)
    {
        res.ok = false;
        res.err = QStringLiteral("群名称最多 20 个字");
    }
    else if (avatar.isEmpty())
    {
        res.ok = false;
        res.err = QStringLiteral("请选择群头像");
    }
    else if (avatar.size() > 512 * 1024)
    {
        res.ok = false;
        res.err = QStringLiteral("群头像数据过大");
    }
    else
    {
        // 随机 6 位群号，冲突就重试
        qint64 group_id = 0;
        for (int attempt = 0; attempt < 10 && group_id == 0; ++attempt)
        {
            const qint64 candidate = QRandomGenerator::global()->bounded(100000, 1000000);

            QSqlQuery q;
            q.prepare("INSERT OR IGNORE INTO groups(group_id, name, avatar, owner_id, created_at) "
                      "VALUES (?, ?, ?, ?, ?);");
            q.addBindValue(candidate);
            q.addBindValue(name);
            q.addBindValue(avatar);
            q.addBindValue(me.m_user_id);
            q.addBindValue(QDateTime::currentMSecsSinceEpoch());
            if (q.exec() && q.numRowsAffected() > 0)
                group_id = candidate;
        }

        if (group_id == 0)
        {
            res.ok = false;
            res.err = QStringLiteral("群号生成失败，请重试");
        }
        else
        {
            // 创建者自动入群
            QSqlQuery m;
            m.prepare("INSERT OR IGNORE INTO group_members(group_id, user_id, joined_at) "
                      "VALUES (?, ?, ?);");
            m.addBindValue(group_id);
            m.addBindValue(me.m_user_id);
            m.addBindValue(QDateTime::currentMSecsSinceEpoch());
            m.exec();

            res.ok = true;
            res.group_id = group_id;
            res.name = name;
            res.avatar = avatar;
        }
    }

    Protocol::MessageData out;
    out.type = Protocol::MessageType::Group_create_result;
    out.request_id = msg.request_id;
    out.data = res.toJson();
    sendMessage(sc, out);
}

void ChatServer::handleGroupSearchMsg(QTcpSocket *sc, const Protocol::MessageData &msg)
{
    auto req = Protocol::GroupSearchRequest::fromJson(msg.data);
    const qint64 me = m_clients[sc].m_user_id;
    Protocol::GroupSearchResult res;

    if (req && me > 0)
    {
        QSqlQuery q;
        q.prepare("SELECT g.name, "
                  "       (SELECT COUNT(*) FROM group_members m WHERE m.group_id = g.group_id) "
                  "FROM groups g WHERE g.group_id = ?;");
        q.addBindValue(req->group_id);

        if (q.exec() && q.next())
        {
            res.found = true;
            res.group_id = req->group_id;
            res.name = q.value(0).toString();
            res.member_count = q.value(1).toInt();
            res.joined = isGroupMember(req->group_id, me);

            QSqlQuery p;
            p.prepare("SELECT 1 FROM group_requests "
                      "WHERE group_id = ? AND from_id = ? AND status = 0;");
            p.addBindValue(req->group_id);
            p.addBindValue(me);
            res.requested = p.exec() && p.next();
        }
    }

    Protocol::MessageData out;
    out.type = Protocol::MessageType::Group_search_result;
    out.request_id = msg.request_id;
    out.data = res.toJson();
    sendMessage(sc, out);
}

void ChatServer::handleGroupJoinMsg(QTcpSocket *sc, const Protocol::MessageData &msg)
{
    auto req = Protocol::GroupJoinRequest::fromJson(msg.data);
    const ClientInfo &me = m_clients[sc];
    Protocol::OperationResult res;

    if (!req || me.m_user_id <= 0)
    {
        res.ok = false;
        res.message = QStringLiteral("请求格式非法");
    }
    else
    {
        QSqlQuery g;
        g.prepare("SELECT name FROM groups WHERE group_id = ?;");
        g.addBindValue(req->group_id);

        if (!g.exec() || !g.next())
        {
            res.ok = false;
            res.message = QStringLiteral("群号不存在");
        }
        else if (isGroupMember(req->group_id, me.m_user_id))
        {
            res.ok = false;
            res.message = QStringLiteral("你已经在群里了");
        }
        else if (groupMemberCount(req->group_id) >= GroupRules::kMemberLimit)
        {
            res.ok = false;
            res.message = QStringLiteral("群成员已达 %1 人上限").arg(GroupRules::kMemberLimit);
        }
        else
        {
            const QString group_name = g.value(0).toString();

            QSqlQuery p;
            p.prepare("SELECT 1 FROM group_requests "
                      "WHERE group_id = ? AND from_id = ? AND status = 0;");
            p.addBindValue(req->group_id);
            p.addBindValue(me.m_user_id);

            if (p.exec() && p.next())
            {
                res.ok = false;
                res.message = QStringLiteral("已提交过申请，等待群主处理");
            }
            else
            {
                const qint64 now = QDateTime::currentMSecsSinceEpoch();
                QSqlQuery ins;
                ins.prepare("INSERT INTO group_requests(group_id, from_id, message, created_at, status) "
                            "VALUES (?, ?, ?, ?, 0);");
                ins.addBindValue(req->group_id);
                ins.addBindValue(me.m_user_id);
                ins.addBindValue(req->message);
                ins.addBindValue(now);

                if (!ins.exec())
                {
                    LOG_DEBUG() << "写入群申请失败:" << ins.lastError().text();
                    res.ok = false;
                    res.message = QStringLiteral("服务端保存申请失败");
                }
                else
                {
                    res.ok = true;
                    res.message = QStringLiteral("申请已提交，等待群主同意");

                    // 只推给群主
                    const qint64 owner = groupOwnerId(req->group_id);
                    if (QTcpSocket *owner_sc = findSocketByUserId(owner))
                    {
                        Protocol::GroupRequestPush push;
                        push.group_id      = req->group_id;
                        push.group_name    = group_name;
                        push.from_id       = me.m_user_id;
                        push.from_account  = me.m_account;
                        push.from_nickname = me.m_nickname;
                        push.message       = req->message;
                        push.ts            = now;

                        Protocol::MessageData out;
                        out.type = Protocol::MessageType::Group_request_push;
                        out.data = push.toJson();
                        sendMessage(owner_sc, out);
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

void ChatServer::sendGroupRequestList(QTcpSocket *sc, qint64 user_id,
                                      const QString &request_id)
{
    Protocol::GroupRequestList list;

    if (user_id > 0)
    {
        // 只查"我是群主"的群下的申请
        QSqlQuery q;
        q.prepare("SELECT r.group_id, g.name, r.from_id, u.account, u.nickname, r.message, r.created_at "
                  "FROM group_requests r "
                  "JOIN groups g ON g.group_id = r.group_id "
                  "JOIN users u ON u.user_id = r.from_id "
                  "WHERE g.owner_id = ? AND r.status = 0 "
                  "ORDER BY r.created_at DESC, r.req_id DESC;");
        q.addBindValue(user_id);

        if (q.exec())
        {
            while (q.next())
            {
                Protocol::GroupRequestPush p;
                p.group_id      = q.value(0).toLongLong();
                p.group_name    = q.value(1).toString();
                p.from_id       = q.value(2).toLongLong();
                p.from_account  = q.value(3).toString();
                p.from_nickname = q.value(4).toString();
                p.message       = q.value(5).toString();
                p.ts            = q.value(6).toLongLong();
                list.requests.append(p);
            }
        }
        else
        {
            LOG_DEBUG() << "查询群申请失败:" << q.lastError().text();
        }
    }

    Protocol::MessageData out;
    out.type = Protocol::MessageType::Group_request_list_result;
    out.request_id = request_id;
    out.data = list.toJson();
    sendMessage(sc, out);
}

void ChatServer::handleGroupRequestListMsg(QTcpSocket *sc, const Protocol::MessageData &msg)
{
    sendGroupRequestList(sc, m_clients[sc].m_user_id, msg.request_id);
}

void ChatServer::handleGroupRequestReplyMsg(QTcpSocket *sc, const Protocol::MessageData &msg)
{
    auto reply = Protocol::GroupRequestReply::fromJson(msg.data);
    const ClientInfo &me = m_clients[sc];
    if (!reply || me.m_user_id <= 0)
        return;

    // 只有群主能处理
    if (groupOwnerId(reply->group_id) != me.m_user_id)
    {
        LOG_DEBUG() << "非群主尝试处理入群申请:" << me.m_user_id << "group" << reply->group_id;
        return;
    }

    if (reply->accept && groupMemberCount(reply->group_id) >= GroupRules::kMemberLimit)
    {
        Protocol::OperationResult result;
        result.ok = false;
        result.message = QStringLiteral("群成员已达 %1 人上限，无法同意该申请")
                             .arg(GroupRules::kMemberLimit);

        Protocol::MessageData out;
        out.type = Protocol::MessageType::Operation_result;
        out.request_id = msg.request_id;
        out.data = result.toJson();
        sendMessage(sc, out);

        sendGroupRequestList(sc, me.m_user_id);
        return;
    }

    QSqlQuery upd;
    upd.prepare("UPDATE group_requests SET status = ? "
                "WHERE group_id = ? AND from_id = ? AND status = 0;");
    upd.addBindValue(reply->accept ? 1 : 2);
    upd.addBindValue(reply->group_id);
    upd.addBindValue(reply->from_id);
    if (!upd.exec())
    {
        LOG_DEBUG() << "更新群申请状态失败:" << upd.lastError().text();
        return;
    }
    if (upd.numRowsAffected() <= 0)
    {
        // 已被其他请求处理过，刷新一下列表即可
        sendGroupRequestList(sc, me.m_user_id);
        return;
    }

    if (reply->accept)
    {
        // 新成员从"当前最大 msg_id"开始，进群前的历史不补
        QSqlQuery add;
        add.prepare("INSERT OR IGNORE INTO group_members(group_id, user_id, joined_at, last_msg_id) "
                    "VALUES (?, ?, ?, "
                    "        COALESCE((SELECT MAX(msg_id) FROM group_messages WHERE group_id = ?), 0));");
        add.addBindValue(reply->group_id);
        add.addBindValue(reply->from_id);
        add.addBindValue(QDateTime::currentMSecsSinceEpoch());
        add.addBindValue(reply->group_id);
        add.exec();

        // 成员数 / 成员资料都变了：版本递增后推群列表和成员快照
        bumpGroupProfileVersion(reply->group_id);
        pushGroupListToMembers(reply->group_id);
        pushGroupMemberList(reply->group_id);
    }

    // 通知申请人结果
    if (QTcpSocket *applicant = findSocketByUserId(reply->from_id))
    {
        Protocol::OperationResult res;
        res.ok = reply->accept;
        res.message = reply->accept ? QStringLiteral("群主同意你加入群聊")
                                    : QStringLiteral("群主拒绝了你的入群申请");

        Protocol::MessageData out;
        out.type = Protocol::MessageType::Operation_result;
        out.data = res.toJson();
        sendMessage(applicant, out);
    }

    // 群主客户端会先乐观移除申请项；以服务端最新列表为准刷新一次，
    // 容量不足等失败情况下也能把申请项恢复回来。
    sendGroupRequestList(sc, me.m_user_id);
}
void ChatServer::handleGroupNicknameSetMsg(QTcpSocket *sc, const Protocol::MessageData &msg)
{
    auto req = Protocol::GroupNicknameSetRequest::fromJson(msg.data);
    const ClientInfo &me = m_clients[sc];

    Protocol::GroupNicknameResult res;
    res.group_id = req ? req->group_id : 0;

    const QString nickname = req ? req->nickname.trimmed() : QString();

    if (!req || me.m_user_id <= 0)
    {
        res.ok = false;
        res.err = QStringLiteral("请求格式非法");
    }
    else if (!isGroupMember(req->group_id, me.m_user_id))
    {
        res.ok = false;
        res.err = QStringLiteral("你不在这个群里");
    }
    else if (nickname.isEmpty())
    {
        res.ok = false;
        res.err = QStringLiteral("群昵称不能为空");
    }
    else if (nickname.size() > 20)
    {
        res.ok = false;
        res.err = QStringLiteral("群昵称最多 20 个字");
    }
    else
    {
        // 群内不能重名：拿"其他成员当前显示名"（自定义优先，否则账号昵称）比，忽略大小写
        QSqlQuery dup;
        dup.prepare("SELECT 1 FROM group_members m "
                    "JOIN users u ON u.user_id = m.user_id "
                    "LEFT JOIN group_member_nicknames n "
                    "  ON n.group_id = m.group_id AND n.user_id = m.user_id "
                    "WHERE m.group_id = ? AND m.user_id <> ? "
                    "  AND lower(COALESCE(n.nickname, u.nickname)) = lower(?) LIMIT 1;");
        dup.addBindValue(req->group_id);
        dup.addBindValue(me.m_user_id);
        dup.addBindValue(nickname);

        if (dup.exec() && dup.next())
        {
            res.ok = false;
            res.err = QStringLiteral("这个群昵称已经被其他成员用了");
        }
        else
        {
            QSqlQuery up;
            up.prepare("INSERT INTO group_member_nicknames(group_id, user_id, nickname, updated_at) "
                       "VALUES (?, ?, ?, ?) "
                       "ON CONFLICT(group_id, user_id) DO UPDATE SET "
                       "  nickname = excluded.nickname, updated_at = excluded.updated_at;");
            up.addBindValue(req->group_id);
            up.addBindValue(me.m_user_id);
            up.addBindValue(nickname);
            up.addBindValue(QDateTime::currentMSecsSinceEpoch());

            if (!up.exec())
            {
                LOG_DEBUG() << "保存群昵称失败:" << up.lastError().text();
                res.ok = false;
                res.err = QStringLiteral("服务端保存失败，请重试");
            }
            else
            {
                res.ok = true;
                res.nickname = nickname;
            }
        }
    }

    Protocol::MessageData out;
    out.type = Protocol::MessageType::Group_nickname_result;
    out.request_id = msg.request_id;
    out.data = res.toJson();
    sendMessage(sc, out);

    // 改完给全体在线成员广播新成员列表（其他开着详情页的人也能看到）
    if (res.ok)
    {
        bumpGroupProfileVersion(res.group_id);
        pushGroupMemberList(res.group_id);
    }
}

void ChatServer::handleGroupRenameMsg(QTcpSocket *sc, const Protocol::MessageData &msg)
{
    auto req = Protocol::GroupRenameRequest::fromJson(msg.data);
    const ClientInfo &me = m_clients[sc];

    const QString name = req ? req->name.trimmed() : QString();

    Protocol::GroupRenameResult res;
    res.group_id = req ? req->group_id : 0;

    QSqlQuery gq;
    qint64 owner_id = 0;
    QString current_avatar;
    bool group_exists = false;
    if (req)
    {
        gq.prepare("SELECT owner_id, avatar FROM groups WHERE group_id = ?;");
        gq.addBindValue(req->group_id);
        if (gq.exec() && gq.next())
        {
            group_exists = true;
            owner_id = gq.value(0).toLongLong();
            current_avatar = gq.value(1).toString();
        }
    }
    const QString avatar = req && !req->avatar.isEmpty() ? req->avatar : current_avatar;

    if (!req || me.m_user_id <= 0)
    {
        res.ok = false;
        res.err = QStringLiteral("请求格式非法");
    }
    else if (!group_exists)
    {
        res.ok = false;
        res.err = QStringLiteral("群不存在");
    }
    else if (owner_id != me.m_user_id)
    {
        res.ok = false;
        res.err = QStringLiteral("只有群主可以修改群资料");
    }
    else if (name.isEmpty())
    {
        res.ok = false;
        res.err = QStringLiteral("群名称不能为空");
    }
    else if (name.size() > 20)
    {
        res.ok = false;
        res.err = QStringLiteral("群名称最多 20 个字");
    }
    else if (avatar.size() > 512 * 1024)
    {
        res.ok = false;
        res.err = QStringLiteral("群头像数据过大");
    }
    else
    {
        QSqlQuery up;
        up.prepare("UPDATE groups SET name = ?, avatar = ? WHERE group_id = ?;");
        up.addBindValue(name);
        up.addBindValue(avatar);
        up.addBindValue(req->group_id);

        if (!up.exec())
        {
            LOG_DEBUG() << "修改群资料失败:" << up.lastError().text();
            res.ok = false;
            res.err = QStringLiteral("服务端保存失败，请重试");
        }
        else
        {
            res.ok = true;
            res.name = name;
            res.avatar = avatar;
        }
    }

    if (res.ok)
    {
        // 所有人都要同步：详情页标题、会话标题、群列表、群头像
        pushGroupRename(res.group_id, res.name, res.avatar);
        pushGroupListToMembers(res.group_id);
    }
    else
    {
        Protocol::MessageData out;
        out.type = Protocol::MessageType::Group_rename_result;
        out.request_id = msg.request_id;
        out.data = res.toJson();
        sendMessage(sc, out);
    }
}

void ChatServer::handleGroupInviteMsg(QTcpSocket *sc, const Protocol::MessageData &msg)
{
    auto req = Protocol::GroupInviteRequest::fromJson(msg.data);
    const ClientInfo &me = m_clients[sc];

    Protocol::GroupInviteResult res;
    res.group_id = req ? req->group_id : 0;
    res.to_id = req ? req->to_id : 0;

    if (!req || me.m_user_id <= 0)
    {
        res.ok = false;
        res.message = QStringLiteral("请求格式非法");
    }
    else if (req->to_id == me.m_user_id)
    {
        res.ok = false;
        res.message = QStringLiteral("不能邀请自己");
    }
    else if (!isGroupMember(req->group_id, me.m_user_id))
    {
        res.ok = false;
        res.message = QStringLiteral("你不在这个群里");
    }
    else
    {
        QSqlQuery g;
        g.prepare("SELECT name, owner_id FROM groups WHERE group_id = ?;");
        g.addBindValue(req->group_id);

        QSqlQuery target;
        target.prepare("SELECT account, nickname FROM users WHERE user_id = ?;");
        target.addBindValue(req->to_id);
        const bool target_exists = target.exec() && target.next();

        if (!g.exec() || !g.next())
        {
            res.ok = false;
            res.message = QStringLiteral("群不存在");
        }
        else if (!target_exists)
        {
            res.ok = false;
            res.message = QStringLiteral("找不到这个用户");
        }
        else if (isGroupMember(req->group_id, req->to_id))
        {
            res.ok = false;
            res.message = QStringLiteral("TA 已经在群里了");
        }
        else if (groupMemberCount(req->group_id) >= GroupRules::kMemberLimit)
        {
            res.ok = false;
            res.message = QStringLiteral("群成员已达 %1 人上限").arg(GroupRules::kMemberLimit);
        }
        else
        {
            // 只能邀请自己的好友
            QSqlQuery f;
            f.prepare("SELECT 1 FROM friends WHERE user_id = ? AND friend_id = ?;");
            f.addBindValue(me.m_user_id);
            f.addBindValue(req->to_id);

            if (!f.exec() || !f.next())
            {
                res.ok = false;
                res.message = QStringLiteral("只能邀请自己的好友");
            }
            else
            {
                QSqlQuery p;
                p.prepare("SELECT 1 FROM group_requests "
                          "WHERE group_id = ? AND from_id = ? AND status = 0;");
                p.addBindValue(req->group_id);
                p.addBindValue(req->to_id);

                if (p.exec() && p.next())
                {
                    res.ok = false;
                    res.message = QStringLiteral("已经邀请过 TA 了，等待群主处理");
                }
                else
                {
                    const QString group_name = g.value(0).toString();
                    const qint64 owner = g.value(1).toLongLong();

                    if (owner == me.m_user_id)
                    {
                        // 群主邀请：直接入群，进群前的历史不补
                        QSqlQuery add;
                        add.prepare("INSERT OR IGNORE INTO group_members(group_id, user_id, joined_at, last_msg_id) "
                                    "VALUES (?, ?, ?, "
                                    "        COALESCE((SELECT MAX(msg_id) FROM group_messages WHERE group_id = ?), 0));");
                        add.addBindValue(req->group_id);
                        add.addBindValue(req->to_id);
                        add.addBindValue(QDateTime::currentMSecsSinceEpoch());
                        add.addBindValue(req->group_id);

                        if (!add.exec())
                        {
                            LOG_DEBUG() << "邀请入群失败:" << add.lastError().text();
                            res.ok = false;
                            res.message = QStringLiteral("服务端保存失败，请重试");
                        }
                        else
                        {
                            res.ok = true;
                            res.added = true;
                            res.message = QStringLiteral("已将 %1 加入群聊")
                                              .arg(groupNickname(req->group_id, req->to_id));

                            // 他之前自己申请过的话，直接入群后把那条申请结掉
                            QSqlQuery close_req;
                            close_req.prepare("UPDATE group_requests SET status = 1 "
                                              "WHERE group_id = ? AND from_id = ? AND status = 0;");
                            close_req.addBindValue(req->group_id);
                            close_req.addBindValue(req->to_id);
                            close_req.exec();

                            bumpGroupProfileVersion(req->group_id);
                            pushGroupListToMembers(req->group_id);
                            pushGroupMemberList(req->group_id);
                        }
                    }
                    else
                    {
                        const QString inviter = me.m_nickname.isEmpty() ? me.m_account : me.m_nickname;
                        const QString message = QStringLiteral("由 %1 邀请加入").arg(inviter);

                        const qint64 now = QDateTime::currentMSecsSinceEpoch();
                        QSqlQuery ins;
                        ins.prepare("INSERT INTO group_requests(group_id, from_id, message, created_at, status) "
                                    "VALUES (?, ?, ?, ?, 0);");
                        ins.addBindValue(req->group_id);
                        ins.addBindValue(req->to_id);
                        ins.addBindValue(message);
                        ins.addBindValue(now);

                        if (!ins.exec())
                        {
                            LOG_DEBUG() << "写入邀请申请失败:" << ins.lastError().text();
                            res.ok = false;
                            res.message = QStringLiteral("服务端保存申请失败");
                        }
                        else
                        {
                            res.ok = true;
                            res.message = QStringLiteral("邀请已发送，等待群主同意");

                            // 只推给群主：申请人（被邀请的好友）等信息照旧，附言里写清是谁邀请的
                            if (QTcpSocket *owner_sc = findSocketByUserId(owner))
                            {
                                Protocol::GroupRequestPush push;
                                push.group_id      = req->group_id;
                                push.group_name    = group_name;
                                push.from_id       = req->to_id;
                                push.from_account  = target.value(0).toString();
                                push.from_nickname = target.value(1).toString();
                                push.message       = message;
                                push.ts            = now;

                                Protocol::MessageData out;
                                out.type = Protocol::MessageType::Group_request_push;
                                out.data = push.toJson();
                                sendMessage(owner_sc, out);
                            }
                        }
                    }
                }
            }
        }
    }

    Protocol::MessageData out;
    out.type = Protocol::MessageType::Group_invite_result;
    out.request_id = msg.request_id;
    out.data = res.toJson();
    sendMessage(sc, out);
}

void ChatServer::deliverPendingGroupRequests(QTcpSocket *sc, qint64 user_id)
{
    QSqlQuery q;
    q.prepare("SELECT r.group_id, g.name, r.from_id, u.account, u.nickname, r.message, r.created_at "
              "FROM group_requests r "
              "JOIN groups g ON g.group_id = r.group_id "
              "JOIN users u ON u.user_id = r.from_id "
              "WHERE g.owner_id = ? AND r.status = 0 "
              "ORDER BY r.created_at DESC, r.req_id DESC;");
    q.addBindValue(user_id);
    if (!q.exec())
    {
        LOG_DEBUG() << "查询待处理群申请失败:" << q.lastError().text();
        return;
    }

    int count = 0;
    while (q.next())
    {
        Protocol::GroupRequestPush push;
        push.group_id      = q.value(0).toLongLong();
        push.group_name    = q.value(1).toString();
        push.from_id       = q.value(2).toLongLong();
        push.from_account  = q.value(3).toString();
        push.from_nickname = q.value(4).toString();
        push.message       = q.value(5).toString();
        push.ts            = q.value(6).toLongLong();

        Protocol::MessageData out;
        out.type = Protocol::MessageType::Group_request_push;
        out.data = push.toJson();
        sendMessage(sc, out);
        ++count;
    }

    if (count > 0)
        LOG_DEBUG() << "给 user_id=" << user_id << "补推了" << count << "条群申请";
}

void ChatServer::handleGroupRemoveMemberMsg(QTcpSocket *sc, const Protocol::MessageData &msg)
{
    auto req = Protocol::GroupRemoveMemberRequest::fromJson(msg.data);
    const ClientInfo &me = m_clients[sc];

    Protocol::GroupRemoveMemberResult res;
    res.group_id = req ? req->group_id : 0;
    res.to_id = req ? req->to_id : 0;

    if (!req || me.m_user_id <= 0)
    {
        res.err = QStringLiteral("请求格式非法");
    }
    else if (groupOwnerId(req->group_id) != me.m_user_id)
    {
        res.err = QStringLiteral("只有群主可以移出群成员");
    }
    else if (req->to_id <= 0 || req->to_id == me.m_user_id)
    {
        res.err = QStringLiteral("不能移出自己");
    }
    else if (!isGroupMember(req->group_id, req->to_id))
    {
        res.err = QStringLiteral("该成员不在群里");
    }
    else
    {
        QString group_name;
        {
            QSqlQuery gn;
            gn.prepare("SELECT name FROM groups WHERE group_id = ?;");
            gn.addBindValue(req->group_id);
            if (gn.exec() && gn.next())
                group_name = gn.value(0).toString();
        }
        QSqlQuery del;
        del.prepare("DELETE FROM group_members WHERE group_id = ? AND user_id = ?;");
        del.addBindValue(req->group_id);
        del.addBindValue(req->to_id);
        bool ok = del.exec();

        QSqlQuery del_nick;
        del_nick.prepare("DELETE FROM group_member_nicknames WHERE group_id = ? AND user_id = ?;");
        del_nick.addBindValue(req->group_id);
        del_nick.addBindValue(req->to_id);
        del_nick.exec();

        if (ok)
        {
            res.ok = true;
            bumpGroupProfileVersion(req->group_id);
            pushGroupListToMembers(req->group_id);
            pushGroupMemberList(req->group_id);

            if (QTcpSocket *removed = findSocketByUserId(req->to_id))
                sendGroupList(removed);
        }
        else
        {
            res.err = QStringLiteral("移出成员失败，请稍后重试");
        }
    }

    Protocol::MessageData out;
    out.type = Protocol::MessageType::Group_remove_member_result;
    out.request_id = msg.request_id;
    out.data = res.toJson();
    sendMessage(sc, out);
}

void ChatServer::handleGroupLeaveMsg(QTcpSocket *sc, const Protocol::MessageData &msg)
{
    auto req = Protocol::GroupLeaveRequest::fromJson(msg.data);
    const ClientInfo &me = m_clients[sc];

    Protocol::GroupLeaveResult res;
    res.group_id = req ? req->group_id : 0;

    if (!req)
    {
        res.err = QStringLiteral("请求格式错误");
    }
    else if (me.m_user_id <= 0)
    {
        res.err = QStringLiteral("未登录");
    }
    else if (!isGroupMember(req->group_id, me.m_user_id))
    {
        res.err = QStringLiteral("你不在这个群里");
    }
    else if (groupOwnerId(req->group_id) == me.m_user_id)
    {
        // 群主必须先把群主转给别人，或直接解散群聊。
        res.err = QStringLiteral("群主不能直接退出群聊，请先转移群主或解散群聊");
    }
    else
    {
        SqlScope sql_scope(QStringLiteral("group.leave"));
        bool ok = true;

        QSqlQuery del_member;
        del_member.prepare("DELETE FROM group_members WHERE group_id = ? AND user_id = ?;");
        del_member.addBindValue(req->group_id);
        del_member.addBindValue(me.m_user_id);
        ok = del_member.exec() && ok;

        QSqlQuery del_nick;
        del_nick.prepare("DELETE FROM group_member_nicknames WHERE group_id = ? AND user_id = ?;");
        del_nick.addBindValue(req->group_id);
        del_nick.addBindValue(me.m_user_id);
        del_nick.exec();

        if (ok)
        {
            bumpGroupProfileVersion(req->group_id);
            pushGroupMemberList(req->group_id);
            pushGroupListToMembers(req->group_id);
            res.ok = true;
        }
        else
        {
            res.err = QStringLiteral("退出群聊失败，请稍后重试");
        }
    }

    Protocol::MessageData out;
    out.type = Protocol::MessageType::Group_leave_result;
    out.request_id = msg.request_id;
    out.data = res.toJson();
    sendMessage(sc, out);
}

void ChatServer::handleGroupTransferOwnerMsg(QTcpSocket *sc, const Protocol::MessageData &msg)
{
    auto req = Protocol::GroupTransferOwnerRequest::fromJson(msg.data);
    const ClientInfo &me = m_clients[sc];

    Protocol::GroupTransferOwnerResult res;
    res.group_id = req ? req->group_id : 0;
    res.to_id = req ? req->to_id : 0;

    if (!req || me.m_user_id <= 0)
    {
        res.err = QStringLiteral("请求格式非法");
    }
    else if (req->to_id <= 0 || req->to_id == me.m_user_id)
    {
        res.err = QStringLiteral("不能把群主转移给自己");
    }
    else if (groupOwnerId(req->group_id) <= 0)
    {
        res.err = QStringLiteral("群不存在");
    }
    else if (groupOwnerId(req->group_id) != me.m_user_id)
    {
        res.err = QStringLiteral("只有群主可以转移群主");
    }
    else if (!isGroupMember(req->group_id, req->to_id))
    {
        res.err = QStringLiteral("对方不在群里");
    }
    else
    {
        SqlScope sql_scope(QStringLiteral("group.transfer_owner"));

        QSqlQuery upd;
        upd.prepare("UPDATE groups SET owner_id = ? WHERE group_id = ? AND owner_id = ?;");
        upd.addBindValue(req->to_id);
        upd.addBindValue(req->group_id);
        upd.addBindValue(me.m_user_id);

        if (!upd.exec() || upd.numRowsAffected() <= 0)
        {
            LOG_DEBUG() << "转移群主失败:" << upd.lastError().text();
            res.err = QStringLiteral("转移群主失败，请稍后重试");
        }
        else
        {
            res.ok = true;
            bumpGroupProfileVersion(req->group_id);
            // 先推成员快照（新群主排第一）和群列表（owner_id 同步），再回执结果。
            pushGroupMemberList(req->group_id);
            pushGroupListToMembers(req->group_id);

            // 待处理的入群申请归新群主处理：老群主清掉旧列表，新群主拿到最新列表。
            sendGroupRequestList(sc, me.m_user_id);
            if (QTcpSocket *new_owner_sc = findSocketByUserId(req->to_id))
                sendGroupRequestList(new_owner_sc, req->to_id);
        }
    }

    Protocol::MessageData out;
    out.type = Protocol::MessageType::Group_transfer_owner_result;
    out.request_id = msg.request_id;
    out.data = res.toJson();
    sendMessage(sc, out);
}

void ChatServer::handleGroupDissolveMsg(QTcpSocket *sc, const Protocol::MessageData &msg)
{
    auto req = Protocol::GroupDissolveRequest::fromJson(msg.data);
    const ClientInfo &me = m_clients[sc];

    Protocol::GroupDissolveResult res;
    res.group_id = req ? req->group_id : 0;

    if (!req || me.m_user_id <= 0)
    {
        res.err = QStringLiteral("请求格式非法");
    }
    else if (groupOwnerId(req->group_id) <= 0)
    {
        res.err = QStringLiteral("群不存在");
    }
    else if (groupOwnerId(req->group_id) != me.m_user_id)
    {
        res.err = QStringLiteral("只有群主可以解散群聊");
    }
    else
    {
        SqlScope sql_scope(QStringLiteral("group.dissolve"));

        const QList<qint64> member_ids = groupMemberIds(req->group_id);
        QSqlDatabase db = QSqlDatabase::database();
        bool ok = db.transaction();
        if (ok)
        {
            const char *sqls[] = {
                "DELETE FROM group_member_nicknames WHERE group_id = ?;",
                "DELETE FROM group_messages WHERE group_id = ?;",
                "DELETE FROM group_requests WHERE group_id = ?;",
                "DELETE FROM group_members WHERE group_id = ?;",
                "DELETE FROM groups WHERE group_id = ?;"
            };

            QSqlQuery q(db);
            for (const char *sql : sqls)
            {
                q.prepare(QString::fromLatin1(sql));
                q.addBindValue(req->group_id);
                if (!q.exec())
                {
                    LOG_DEBUG() << "解散群聊删除数据失败:" << q.lastError().text();
                    ok = false;
                    break;
                }
            }
            if (ok)
                ok = db.commit();
            else
                db.rollback();
        }

        if (!ok)
        {
            res.err = QStringLiteral("解散群聊失败，请稍后重试");
        }
        else
        {
            res.ok = true;

            // 给所有原成员推最新群列表，再广播解散结果；成功后不再单独回执。
            const QHash<qint64, Protocol::GroupListResponse> lists = buildGroupLists(member_ids);
            Protocol::MessageData dmsg;
            dmsg.type = Protocol::MessageType::Group_dissolve_result;
            dmsg.data = res.toJson();
            const QByteArray frame = Protocol::pack(dmsg);

            for (qint64 id : member_ids)
            {
                if (QTcpSocket *member_sc = findSocketByUserId(id))
                {
                    sendGroupListResult(member_sc, lists.value(id));
                    sendFrame(member_sc, frame);
                }
            }
            return;
        }
    }

    Protocol::MessageData out;
    out.type = Protocol::MessageType::Group_dissolve_result;
    out.request_id = msg.request_id;
    out.data = res.toJson();
    sendMessage(sc, out);
}
