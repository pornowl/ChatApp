// 个人资料、在线状态、正在输入、好友设置
#include "chatserver.h"
#include "logger.h"
#include "accountrules.h"

#include <QDateTime>
#include <QSet>

QList<qint64> ChatServer::relatedUserIds(qint64 user_id) const
{
    QSet<qint64> ids;

    QSqlQuery friends;
    friends.prepare("SELECT friend_id FROM friends WHERE user_id = ?;");
    friends.addBindValue(user_id);
    if (friends.exec())
        while (friends.next())
            ids.insert(friends.value(0).toLongLong());

    // 同群成员也能看到资料/在线状态
    QSqlQuery groups;
    groups.prepare("SELECT DISTINCT m2.user_id "
                   "FROM group_members m1 "
                   "JOIN group_members m2 ON m2.group_id = m1.group_id "
                   "WHERE m1.user_id = ? AND m2.user_id <> ?;");
    groups.addBindValue(user_id);
    groups.addBindValue(user_id);
    if (groups.exec())
        while (groups.next())
            ids.insert(groups.value(0).toLongLong());

    ids.remove(user_id);
    return ids.values();
}

void ChatServer::broadcastPresence(qint64 user_id, bool online)
{
    if (user_id <= 0)
        return;

    Protocol::PresenceUpdate event;
    event.uid = user_id;
    event.online = online;

    Protocol::MessageData out;
    out.type = Protocol::MessageType::Presence_update;
    out.data = event.toJson();

    const QByteArray frame = Protocol::pack(out);
    if (frame.isEmpty())
        return;

    for (qint64 peer : relatedUserIds(user_id))
    {
        if (QTcpSocket *sc = findSocketByUserId(peer))
            sendFrame(sc, frame, false);
    }
}

void ChatServer::broadcastProfileUpdated(qint64 user_id)
{
    QSqlQuery q;
    q.prepare("SELECT account, nickname, avatar, signature FROM users WHERE user_id = ?;");
    q.addBindValue(user_id);
    if (!q.exec() || !q.next())
        return;

    Protocol::ProfileUpdated event;
    event.uid = user_id;
    event.account = q.value(0).toString();
    event.nickname = q.value(1).toString();
    event.avatar = q.value(2).toString();
    event.signature = q.value(3).toString();

    Protocol::MessageData out;
    out.type = Protocol::MessageType::Profile_updated;
    out.data = event.toJson();

    const QByteArray frame = Protocol::pack(out);
    if (!frame.isEmpty())
    {
        for (qint64 peer : relatedUserIds(user_id))
        {
            if (QTcpSocket *sc = findSocketByUserId(peer))
                sendFrame(sc, frame, false);
        }
    }

    // 所有所在群的成员资料版本递增并广播最新快照
    QSqlQuery groups;
    groups.prepare("SELECT group_id FROM group_members WHERE user_id = ?;");
    groups.addBindValue(user_id);
    if (!groups.exec())
        return;

    const QList<qint64> group_ids = [&groups]()
    {
        QList<qint64> ids;
        while (groups.next())
            ids.append(groups.value(0).toLongLong());
        return ids;
    }();

    for (qint64 group_id : group_ids)
    {
        bumpGroupProfileVersion(group_id);
        pushGroupMemberList(group_id);
        pushGroupListToMembers(group_id);
    }
}

void ChatServer::handleProfileUpdateMsg(QTcpSocket *sc, const Protocol::MessageData &msg)
{
    auto req = Protocol::ProfileUpdateRequest::fromJson(msg.data);
    const ClientInfo &me = m_clients[sc];

    Protocol::ProfileUpdateResult res;
    res.uid = me.m_user_id;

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
        const AccountRules::CheckResult nickname_check =
            AccountRules::checkNickname(req->nickname);
        if (!nickname_check.ok)
        {
            res.err = nickname_check.error;
        }
        else if (req->signature.size() > 100)
        {
            res.err = QStringLiteral("签名最多 100 个字符");
        }
        else if (req->avatar.size() > 512 * 1024)
        {
            res.err = QStringLiteral("头像数据过大");
        }
        else
        {
            const QString requested_account = req->account.trimmed();
            const QString new_account = requested_account.isEmpty()
                                            ? me.m_account
                                            : requested_account;
            const AccountRules::CheckResult account_check =
                AccountRules::checkAccount(new_account);
            bool account_ok = account_check.ok;
            if (!account_ok)
            {
                res.err = account_check.error;
            }
            else if (new_account != me.m_account)
            {
                QSqlQuery dup;
                dup.prepare("SELECT 1 FROM users WHERE account = ? AND user_id != ?;");
                dup.addBindValue(new_account);
                dup.addBindValue(me.m_user_id);
                if (dup.exec() && dup.next())
                {
                    res.err = QStringLiteral("账号已被占用");
                    account_ok = false;
                }
            }

            if (account_ok)
            {
                QSqlQuery q;
                q.prepare("UPDATE users SET account = ?, nickname = ?, signature = ?, avatar = ? "
                          "WHERE user_id = ?;");
                q.addBindValue(account_check.value);
                q.addBindValue(nickname_check.value);
                q.addBindValue(req->signature);
                q.addBindValue(req->avatar);
                q.addBindValue(me.m_user_id);

                if (q.exec())
                {
                    m_clients[sc].m_account = account_check.value;
                    m_clients[sc].m_nickname = nickname_check.value;
                    res.ok = true;
                    res.account = account_check.value;
                    res.nickname = nickname_check.value;
                    res.signature = req->signature;
                    res.avatar = req->avatar;
                }
                else
                {
                    res.err = QStringLiteral("资料保存失败");
                }
            }
        }
    }

    Protocol::MessageData out;
    out.type = Protocol::MessageType::Profile_update_result;
    out.request_id = msg.request_id;
    out.data = res.toJson();
    sendMessage(sc, out);

    if (res.ok)
        broadcastProfileUpdated(me.m_user_id);
}

void ChatServer::handleFriendSettingsMsg(QTcpSocket *sc, const Protocol::MessageData &msg)
{
    auto req = Protocol::FriendSettingsRequest::fromJson(msg.data);
    const ClientInfo &me = m_clients[sc];

    Protocol::FriendSettingsResult res;
    res.uid = req ? req->uid : 0;

    if (!req)
    {
        res.err = QStringLiteral("请求格式错误");
    }
    else if (me.m_user_id <= 0)
    {
        res.err = QStringLiteral("未登录");
    }
    else if (req->remark.size() > 32)
    {
        res.err = QStringLiteral("备注最多 32 个字符");
    }
    else
    {
        QSqlQuery q;
        q.prepare("UPDATE friends SET remark = ?, muted = ?, blocked = ? "
                  "WHERE user_id = ? AND friend_id = ?;");
        q.addBindValue(req->remark);
        q.addBindValue(req->muted ? 1 : 0);
        q.addBindValue(req->blocked ? 1 : 0);
        q.addBindValue(me.m_user_id);
        q.addBindValue(req->uid);

        if (q.exec() && q.numRowsAffected() > 0)
        {
            res.ok = true;
            res.remark = req->remark;
            res.muted = req->muted;
            res.blocked = req->blocked;
        }
        else
        {
            res.err = QStringLiteral("好友不存在");
        }
    }

    Protocol::MessageData out;
    out.type = Protocol::MessageType::Friend_settings_result;
    out.request_id = msg.request_id;
    out.data = res.toJson();
    sendMessage(sc, out);
}

void ChatServer::handleTypingMsg(QTcpSocket *sc, const Protocol::MessageData &msg)
{
    auto req = Protocol::TypingEvent::fromJson(msg.data);
    const ClientInfo &me = m_clients[sc];
    if (!req || me.m_user_id <= 0)
        return;

    if (req->peer_type == 0)
    {
        QSqlQuery check;
        check.prepare("SELECT 1 FROM friends WHERE user_id = ? AND friend_id = ? AND blocked = 0;");
        check.addBindValue(me.m_user_id);
        check.addBindValue(req->peer_id);
        if (!check.exec() || !check.next())
            return;

        if (QTcpSocket *target = findSocketByUserId(req->peer_id))
        {
            Protocol::TypingEvent event;
            event.from_id = me.m_user_id;
            event.peer_type = 0;
            event.peer_id = me.m_user_id;
            event.typing = req->typing;
            Protocol::MessageData out;
            out.type = Protocol::MessageType::Typing;
            out.data = event.toJson();
            sendMessage(target, out);
        }
        return;
    }

    if (req->peer_type == 1 && isGroupMember(req->peer_id, me.m_user_id))
    {
        Protocol::TypingEvent event;
        event.from_id = me.m_user_id;
        event.peer_type = 1;
        event.peer_id = req->peer_id;
        event.typing = req->typing;
        Protocol::MessageData out;
        out.type = Protocol::MessageType::Typing;
        out.data = event.toJson();
        const QByteArray frame = Protocol::pack(out);
        if (frame.isEmpty())
            return;

        for (qint64 member_id : groupMemberIds(req->peer_id))
        {
            if (member_id == me.m_user_id)
                continue;
            if (QTcpSocket *member = findSocketByUserId(member_id))
                sendFrame(member, frame, false);
        }
    }
}
