#include "friendrepository.h"
#include "sqlhelpers.h"

namespace FriendRepository {

static const QString friendSelect = QStringLiteral(
    "SELECT u.user_id,u.account,u.nickname,u.avatar,u.signature,f.remark,f.muted,f.blocked "
    "FROM friends f JOIN users u ON u.user_id=f.friend_id");

static Protocol::FriendInfo readFriend(const QSqlQuery &q)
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
    return info;
}

QList<Protocol::FriendRequestPush> pendingRequests(qint64 userId, bool *ok)
{
    if (ok) *ok = false;
    auto q = Sql::run("SELECT fr.from_id,u.account,u.nickname,fr.message,fr.created_at "
                      "FROM friend_requests fr JOIN users u ON u.user_id=fr.from_id "
                      "WHERE fr.to_id=? AND fr.status=0 ORDER BY fr.created_at DESC,fr.req_id DESC", {userId});
    QList<Protocol::FriendRequestPush> requests;
    while (q.next())
    {
        Protocol::FriendRequestPush push;
        push.from_id       = q.value(0).toLongLong();
        push.from_account  = q.value(1).toString();
        push.from_nickname = q.value(2).toString();
        push.message       = q.value(3).toString();
        push.ts            = q.value(4).toLongLong();
        requests.append(push);
    }
    if (!q.isActive() || q.lastError().isValid())
        return {};
    if (ok) *ok = true;
    return requests;
}

std::optional<QList<Protocol::FriendInfo>> list(qint64 userId)
{
    auto q = Sql::run(friendSelect + " WHERE f.user_id=?", {userId});
    if (!q.isActive())
        return std::nullopt;
    QList<Protocol::FriendInfo> result;
    while (q.next())
        result.append(readFriend(q));
    if (q.lastError().isValid())
        return std::nullopt;
    return result;
}

std::optional<Protocol::FriendInfo> profile(qint64 userId, qint64 friendId)
{
    auto q = Sql::run(friendSelect + " WHERE f.user_id=? AND f.friend_id=?", {userId, friendId});
    if (!q.next())
        return std::nullopt;
    return readFriend(q);
}

ChatPermission chatPermission(qint64 sender, qint64 recipient)
{
    auto q = Sql::run("SELECT a.blocked,b.blocked FROM friends a JOIN friends b "
                      "ON b.user_id=a.friend_id AND b.friend_id=a.user_id "
                      "WHERE a.user_id=? AND a.friend_id=?", {sender, recipient});
    if (!q.isActive())
        return ChatPermission::QueryFailed;
    if (!q.next())
        return q.lastError().isValid() ? ChatPermission::QueryFailed : ChatPermission::NotFriends;
    if (q.value(0).toBool())
        return ChatPermission::BlockedBySelf;
    return q.value(1).toBool() ? ChatPermission::BlockedByPeer : ChatPermission::Allowed;
}

std::optional<bool> blocked(qint64 userId, qint64 friendId)
{
    auto q = Sql::run("SELECT blocked FROM friends WHERE user_id=? AND friend_id=?", {userId, friendId});
    if (!q.next())
        return std::nullopt;
    return q.value(0).toBool();
}

bool areFriends(qint64 userId, qint64 friendId)
{
    return blocked(userId, friendId).has_value();
}

bool hasPendingRequest(qint64 from, qint64 to)
{
    return Sql::run("SELECT 1 FROM friend_requests WHERE from_id=? AND to_id=? AND status=0",
                    {from, to}).next();
}

QList<Protocol::FriendCandidate> search(qint64 userId, const QString &keyword)
{
    auto q = Sql::run("SELECT user_id,account,nickname,avatar,signature FROM users "
                      "WHERE account=? COLLATE NOCASE LIMIT 1", {keyword});
    QList<Protocol::FriendCandidate> users;
    while (q.next()) {
        Protocol::FriendCandidate c;
        c.id       = q.value(0).toLongLong();
        c.account  = q.value(1).toString();
        c.nickname = q.value(2).toString();
        c.avatar   = q.value(3).toString();
        c.signature = q.value(4).toString();
        c.is_friend = c.id == userId || areFriends(userId, c.id);
        c.requested = hasPendingRequest(userId, c.id);
        users.append(c);
    }
    return users;
}

bool createRequest(qint64 from, qint64 to, qint64 now, const QString &message)
{
    return Sql::run("INSERT INTO friend_requests(from_id,to_id,created_at,status,message) VALUES(?,?,?,0,?)",
                    {from, to, now, message}).isActive();
}

bool reply(qint64 from, qint64 to, bool accept)
{
    return Sql::transaction([&] {
        auto update = Sql::run("UPDATE friend_requests SET status=? WHERE from_id=? AND to_id=? AND status=0",
                               {accept ? 1 : 2, from, to});
        if (update.numRowsAffected() <= 0)
            return false;
        if (!accept)
            return true;

        // 反向申请与双向好友关系一起提交。
        return Sql::run("UPDATE friend_requests SET status=1 WHERE from_id=? AND to_id=? AND status=0",
                        {to, from}).isActive()
            && Sql::run("INSERT OR IGNORE INTO friends(user_id,friend_id) VALUES(?,?),(?,?)",
                        {to, from, from, to}).isActive();
    });
}

bool remove(qint64 userId, qint64 peerId)
{
    return Sql::run("DELETE FROM friends WHERE (user_id=? AND friend_id=?) OR (user_id=? AND friend_id=?)",
                    {userId, peerId, peerId, userId}).isActive();
}

bool updateSettings(qint64 userId, const Protocol::FriendSettingsRequest &settings)
{
    return Sql::run("UPDATE friends SET remark=?,muted=?,blocked=? WHERE user_id=? AND friend_id=?",
                    {settings.remark, int(settings.muted), int(settings.blocked), userId, settings.uid})
        .numRowsAffected() > 0;
}

} // namespace FriendRepository
