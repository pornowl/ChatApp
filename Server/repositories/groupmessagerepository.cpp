#include "groupmessagerepository.h"
#include "sqlhelpers.h"

namespace GroupMessageRepository {

qint64 save(qint64 groupId, qint64 senderId, const QString &body, int kind,
            qint64 timestamp, const QList<qint64> &online_ids)
{
    qint64 msg_id = 0;
    const bool ok = Sql::transaction([&] {
        auto ins = Sql::run("INSERT INTO group_messages(group_id,from_id,body,kind,created_at) VALUES(?,?,?,?,?)",
                            {groupId, senderId, body, kind, timestamp});
        if (!ins.isActive())
            return false;
        msg_id = ins.lastInsertId().toLongLong();
        if (msg_id <= 0)
            return false;

        constexpr int kChunk = 400;

        for (int start = 0; start < online_ids.size(); start += kChunk)
        {
            const QList<qint64> part = online_ids.mid(start, kChunk);

            QStringList placeholders;
            for (int i = 0; i < part.size(); ++i)
                placeholders.append(QStringLiteral("?"));

            QSqlQuery upd;
            upd.prepare("UPDATE group_members SET last_msg_id = ? "
                        "WHERE group_id = ? AND last_msg_id < ? "
                        "AND user_id IN (" + placeholders.join(QLatin1Char(',')) + ");");
            upd.addBindValue(msg_id);
            upd.addBindValue(groupId);
            upd.addBindValue(msg_id);
            for (qint64 id : part)
                upd.addBindValue(id);

            if (!upd.exec()) {
                LOG_WARNING() << upd.lastError().text();
                return false;
            }
        }
        return true;
    });
    return ok ? msg_id : 0;
}

QList<GroupCursor> cursors(qint64 userId)
{
    auto groups = Sql::run("SELECT group_id,last_msg_id FROM group_members WHERE user_id=?", {userId});
    QList<GroupCursor> list;
    while (groups.next())
        list.append({groups.value(0).toLongLong(), groups.value(1).toLongLong()});
    return list;
}

QList<Protocol::GroupChatPush> after(qint64 groupId, qint64 last)
{
    auto q = Sql::run("SELECT msg_id,from_id,body,created_at,kind FROM group_messages "
                      "WHERE group_id=? AND msg_id>? ORDER BY msg_id LIMIT 200", {groupId, last});
    QList<Protocol::GroupChatPush> messages;
    while (q.next()) {
        Protocol::GroupChatPush push;
        push.group_id      = groupId;
        push.msg_id        = q.value(0).toLongLong();
        push.from_id       = q.value(1).toLongLong();
        push.text          = q.value(2).toString();
        push.ts            = q.value(3).toLongLong();
        push.kind          = q.value(4).toInt();
        messages.append(push);
    }
    return messages;
}

bool advance(qint64 groupId, qint64 userId, qint64 last)
{
    return Sql::run("UPDATE group_members SET last_msg_id=? WHERE group_id=? AND user_id=? AND last_msg_id<?",
                    {last, groupId, userId, last}).isActive();
}

} // namespace GroupMessageRepository
