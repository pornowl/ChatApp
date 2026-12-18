#include "grouprepository.h"
#include "sqlhelpers.h"
#include "servermetrics.h"

namespace GroupRepository {

// 入群前的消息不补发，初始游标取群内最新消息。
static bool addMember(qint64 groupId, qint64 userId, qint64 now)
{
    return Sql::run("INSERT OR IGNORE INTO group_members(group_id,user_id,joined_at,last_msg_id) "
                    "VALUES(?,?,?,COALESCE((SELECT MAX(msg_id) FROM group_messages WHERE group_id=?),0))",
                    {groupId, userId, now, groupId}).isActive();
}

bool isGroupMember(qint64 group_id, qint64 user_id)
{
    QSqlQuery q;
    q.prepare("SELECT 1 FROM group_members WHERE group_id = ? AND user_id = ?;");
    q.addBindValue(group_id);
    q.addBindValue(user_id);
    return q.exec() && q.next();
}

qint64 groupOwnerId(qint64 group_id)
{
    QSqlQuery q;
    q.prepare("SELECT owner_id FROM groups WHERE group_id = ?;");
    q.addBindValue(group_id);
    if (q.exec() && q.next())
        return q.value(0).toLongLong();
    return 0;
}

int groupMemberCount(qint64 group_id)
{
    QSqlQuery q;
    q.prepare("SELECT COUNT(*) FROM group_members WHERE group_id = ?;");
    q.addBindValue(group_id);
    if (q.exec() && q.next())
        return q.value(0).toInt();
    return 0;
}

// 群内展示名：群内昵称优先，没设过就用账号昵称
QString groupNickname(qint64 group_id, qint64 user_id)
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
bool buildGroupMemberList(qint64 group_id, Protocol::GroupMemberListResult &res)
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
        m.group_nickname = q.value(5).toString();
        m.is_owner       = q.value(6).toInt() != 0;
        m.joined_at      = q.value(7).toLongLong();
        res.members.append(m);
    }

    return true;
}

QList<qint64> groupMemberIds(qint64 group_id, bool *ok)
{
    if (ok) *ok = false;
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

    if (q.lastError().isValid())
        return {};
    if (ok) *ok = true;
    return ids;
}

void bumpGroupProfileVersion(qint64 group_id)
{
    QSqlQuery q;
    q.prepare("UPDATE groups SET profile_version = profile_version + 1 WHERE group_id = ?;");
    q.addBindValue(group_id);
    if (!q.exec())
        LOG_WARNING() << "递增群资料版本失败 group =" << group_id << q.lastError().text();
}

QHash<qint64, Protocol::GroupListResponse> buildGroupLists(const QList<qint64> &user_ids)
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

        // 只有查询成功的用户才有列表。空列表表示确实没有群聊。
        for (auto id : part)
            result.insert(id, {});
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
        if (q.lastError().isValid())
            for (auto id : part)
                result.remove(id);
    }

    return result;
}

QList<qint64> groupsForUser(qint64 userId)
{
    auto q = Sql::run("SELECT group_id FROM group_members WHERE user_id=?", {userId});
    QList<qint64> ids;
    while (q.next())
        ids.append(q.value(0).toLongLong());
    return ids;
}

std::optional<Summary> summary(qint64 groupId)
{
    auto q = Sql::run("SELECT name,owner_id,avatar FROM groups WHERE group_id=?", {groupId});
    if (!q.next())
        return std::nullopt;
    return Summary{q.value(0).toString(), q.value(1).toLongLong(), q.value(2).toString()};
}

std::optional<Protocol::GroupSearchResult> search(qint64 groupId, qint64 userId, qint64 *owner)
{
    auto q = Sql::run(R"(
        SELECT g.name, g.avatar, g.owner_id,
               (SELECT count(*) FROM group_members WHERE group_id=g.group_id),
               EXISTS(SELECT 1 FROM group_members WHERE group_id=g.group_id AND user_id=?),
               EXISTS(SELECT 1 FROM group_requests WHERE group_id=g.group_id AND from_id=? AND status=0)
        FROM groups g WHERE g.group_id=?
    )", {userId, userId, groupId});
    Protocol::GroupSearchResult result;
    if (!q.isActive())
        return std::nullopt;
    if (q.next())
    {
        result.found = true;
        result.group_id = groupId;
        result.name = q.value(0).toString();
        result.avatar = q.value(1).toString();
        if (owner) *owner = q.value(2).toLongLong();
        result.member_count = q.value(3).toInt();
        result.joined = q.value(4).toBool();
        result.requested = q.value(5).toBool();
    }
    if (q.lastError().isValid())
        return std::nullopt;
    return result;
}

bool create(qint64 groupId, const QString &name, const QString &avatar, qint64 owner, qint64 now)
{
    return Sql::transaction([&] {
        auto q = Sql::run("INSERT OR IGNORE INTO groups(group_id,name,avatar,owner_id,created_at) VALUES(?,?,?,?,?)",
                          {groupId, name, avatar, owner, now});
        return q.numRowsAffected() > 0 && addMember(groupId, owner, now);
    });
}

bool hasPendingRequest(qint64 groupId, qint64 userId)
{
    return Sql::run("SELECT 1 FROM group_requests WHERE group_id=? AND from_id=? AND status=0",
                    {groupId, userId}).next();
}

bool createRequest(qint64 groupId, qint64 userId, const QString &message, qint64 now)
{
    return Sql::run("INSERT INTO group_requests(group_id,from_id,message,created_at,status) VALUES(?,?,?,?,0)",
                    {groupId, userId, message, now}).isActive();
}

QList<Protocol::GroupRequestPush> pendingRequests(qint64 user_id, bool *ok)
{
    if (ok) *ok = false;
    QList<Protocol::GroupRequestPush> requests;
    QSqlQuery q;
    q.prepare("SELECT r.group_id, g.name, r.from_id, u.account, u.nickname, r.message, r.created_at "
              "FROM group_requests r "
              "JOIN groups g ON g.group_id = r.group_id "
              "JOIN users u ON u.user_id = r.from_id "
              "WHERE g.owner_id = ? AND r.status = 0 "
              "ORDER BY r.created_at DESC, r.req_id DESC;");
    q.addBindValue(user_id);
    if (!q.exec()) {
        LOG_DEBUG() << q.lastError().text();
        return requests;
    }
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
        requests.append(push);
    }
    if (!q.isActive() || q.lastError().isValid())
        return {};
    if (ok) *ok = true;
    return requests;
}

ReplyResult reply(qint64 groupId, qint64 userId, bool accept, qint64 now)
{
    bool pending = true;
    const bool ok = Sql::transaction([&] {
        auto q = Sql::run("UPDATE group_requests SET status=? WHERE group_id=? AND from_id=? AND status=0",
                          {accept ? 1 : 2, groupId, userId});
        if (!q.isActive())
            return false;
        pending = q.numRowsAffected() > 0;
        return pending && (!accept || addMember(groupId, userId, now));
    });
    if (!pending)
        return ReplyResult::AlreadyHandled;
    return ok ? ReplyResult::Applied : ReplyResult::Failed;
}

bool invite(qint64 groupId, qint64 userId, qint64 now)
{
    return Sql::transaction([&] {
        return addMember(groupId, userId, now)
            && Sql::run("UPDATE group_requests SET status=1 WHERE group_id=? AND from_id=? AND status=0",
                        {groupId, userId}).isActive();
    });
}

bool nicknameTaken(qint64 groupId, qint64 userId, const QString &nickname)
{
    return Sql::run("SELECT 1 FROM group_members m JOIN users u ON u.user_id=m.user_id "
                    "LEFT JOIN group_member_nicknames n ON n.group_id=m.group_id AND n.user_id=m.user_id "
                    "WHERE m.group_id=? AND m.user_id<>? AND lower(COALESCE(n.nickname,u.nickname))=lower(?) LIMIT 1",
                    {groupId, userId, nickname}).next();
}

bool setNickname(qint64 groupId, qint64 userId, const QString &nickname, qint64 now)
{
    return Sql::run("INSERT INTO group_member_nicknames(group_id,user_id,nickname,updated_at) VALUES(?,?,?,?) "
                    "ON CONFLICT(group_id,user_id) DO UPDATE SET nickname=excluded.nickname,updated_at=excluded.updated_at",
                    {groupId, userId, nickname, now}).isActive();
}

bool rename(qint64 groupId, const QString &name, const QString &avatar)
{
    return Sql::run("UPDATE groups SET name=?,avatar=? WHERE group_id=?", {name, avatar, groupId})
        .numRowsAffected() > 0;
}

bool removeMember(qint64 groupId, qint64 userId)
{
    return Sql::transaction([&] {
        return Sql::run("DELETE FROM group_members WHERE group_id=? AND user_id=?", {groupId, userId}).isActive()
            && Sql::run("DELETE FROM group_member_nicknames WHERE group_id=? AND user_id=?", {groupId, userId}).isActive();
    });
}

bool transferOwner(qint64 groupId, qint64 owner, qint64 successor)
{
    return Sql::run("UPDATE groups SET owner_id=? WHERE group_id=? AND owner_id=?",
                    {successor, groupId, owner}).numRowsAffected() > 0;
}

bool dissolve(qint64 groupId, QList<qint64> *pendingApplicants)
{
    QList<qint64> applicants;
    const bool committed = Sql::transaction([&] {
        if (pendingApplicants) {
            auto q = Sql::run("SELECT DISTINCT from_id FROM group_requests WHERE group_id=? AND status=0",
                              {groupId});
            while (q.next())
                applicants.append(q.value(0).toLongLong());
            if (!q.isActive() || q.lastError().isValid())
                return false;
        }
        const char *sqls[] = {
            "DELETE FROM group_member_nicknames WHERE group_id = ?;",
            "DELETE FROM group_messages WHERE group_id = ?;",
            "DELETE FROM group_requests WHERE group_id = ?;",
            "DELETE FROM group_members WHERE group_id = ?;",
            "DELETE FROM groups WHERE group_id = ?;"
        };
        for (const char *sql : sqls) {
            if (!Sql::run(QString::fromLatin1(sql), {groupId}).isActive())
                return false;
        }
        return true;
    });
    if (committed && pendingApplicants)
        *pendingApplicants = applicants;
    return committed;
}

} // namespace GroupRepository
