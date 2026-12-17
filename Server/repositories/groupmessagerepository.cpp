#include "groupmessagerepository.h"
#include "sqlhelpers.h"
#include <QUuid>

namespace GroupMessageRepository {

qint64 save(qint64 groupId, qint64 senderId, const QString &body, int kind,
            qint64 timestamp, const QList<qint64> &confirmedIds)
{
    return saveOnce({senderId, groupId, body, kind, timestamp,
                     QUuid::createUuid().toString(QUuid::WithoutBraces), {}}, confirmedIds).messageId;
}

MessageSaveResult saveOnce(const MessageWrite &message, const QList<qint64> &confirmedIds)
{
    MessageSaveResult result;
    const bool ok = Sql::transaction([&] {
        result = MessageInsert::insertOnce(MessageInsert::Channel::Group, message);
        // 重试可能发生在其他成员上线后，不能用新的在线名单重放游标更新。
        if (result.status != MessageSaveStatus::Inserted)
            return result.status != MessageSaveStatus::Failed;

        const auto groupId = message.targetId;
        const auto msg_id = result.messageId;
        constexpr int kChunk = 400;

        for (int start = 0; start < confirmedIds.size(); start += kChunk)
        {
            const QList<qint64> part = confirmedIds.mid(start, kChunk);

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
    return ok ? result : MessageSaveResult{};
}

QList<GroupCursor> cursors(qint64 userId)
{
    auto groups = Sql::run("SELECT group_id,last_msg_id FROM group_members WHERE user_id=?", {userId});
    QList<GroupCursor> list;
    while (groups.next())
        list.append({groups.value(0).toLongLong(), groups.value(1).toLongLong()});
    return list;
}

static QList<Protocol::GroupChatPush> readBatch(QSqlQuery &q, qint64 userId, qint64 groupId = 0)
{
    QList<Protocol::GroupChatPush> messages;
    while (q.next()) {
        Protocol::GroupChatPush push;
        push.group_id      = userId > 0 ? q.value(8).toLongLong() : groupId;
        push.msg_id        = q.value(0).toLongLong();
        push.from_id       = q.value(1).toLongLong();
        push.text          = q.value(2).toString();
        push.ts            = q.value(3).toLongLong();
        push.kind          = q.value(4).toInt();
        push.file_name     = q.value(5).toString();
        push.file_size     = q.value(6).toLongLong();
        if (userId > 0 && push.from_id == userId)
            push.request_id = q.value(7).toString();
        push.ack_required = userId > 0;
        messages.append(push);
    }
    return messages;
}

QList<Protocol::GroupChatPush> after(qint64 groupId, qint64 last)
{
    auto q = Sql::run("SELECT msg_id,from_id,body,created_at,kind,file_name,file_size FROM group_messages "
                      "WHERE group_id=? AND msg_id>? ORDER BY msg_id LIMIT 200", {groupId, last});
    return readBatch(q, 0, groupId);
}

QList<Protocol::GroupChatPush> pending(qint64 userId, int limit, qint64 after, bool *ok)
{
    if (ok) *ok = false;
    auto q = Sql::run(
        "SELECT m.msg_id,m.from_id,m.body,m.created_at,m.kind,m.file_name,m.file_size,m.request_id,m.group_id "
        "FROM group_members g JOIN group_messages m ON m.group_id=g.group_id AND m.msg_id>g.last_msg_id "
        "WHERE g.user_id=? AND m.msg_id>? AND NOT EXISTS (SELECT 1 FROM group_delivery_acks a "
        "WHERE a.group_id=g.group_id AND a.user_id=g.user_id AND a.msg_id=m.msg_id) "
        "ORDER BY m.msg_id LIMIT ?", {userId, after, limit});
    const auto messages = readBatch(q, userId);
    if (!q.isActive() || q.lastError().isValid())
        return {};
    if (ok) *ok = true;
    return messages;
}

bool acknowledge(qint64 groupId, qint64 userId, qint64 messageId)
{
    return Sql::transaction([&] {
        auto member = Sql::run(
            "SELECT g.last_msg_id FROM group_members g JOIN group_messages m ON m.group_id=g.group_id "
            "WHERE g.group_id=? AND g.user_id=? AND m.msg_id=?", {groupId, userId, messageId});
        if (!member.next())
            return false;
        const auto cursor = member.value(0).toLongLong();
        member.finish();
        if (messageId <= cursor)
            return true;
        if (!Sql::run("INSERT OR IGNORE INTO group_delivery_acks VALUES(?,?,?)",
                      {groupId, userId, messageId}).isActive())
            return false;

        // msg_id 是全局序号，连续性按群内实际存在的消息判断。
        auto rows = Sql::run(
            "SELECT m.msg_id,a.msg_id FROM group_messages m LEFT JOIN group_delivery_acks a "
            "ON a.group_id=m.group_id AND a.user_id=? AND a.msg_id=m.msg_id "
            "WHERE m.group_id=? AND m.msg_id>? ORDER BY m.msg_id", {userId, groupId, cursor});
        if (!rows.isActive())
            return false;
        auto last = cursor;
        while (rows.next() && !rows.isNull(1))
            last = rows.value(0).toLongLong();
        rows.finish();
        if (last == cursor)
            return true;
        return advance(groupId, userId, last)
            && Sql::run("DELETE FROM group_delivery_acks WHERE group_id=? AND user_id=? AND msg_id<=?",
                        {groupId, userId, last}).isActive();
    });
}

bool advance(qint64 groupId, qint64 userId, qint64 last)
{
    return Sql::run("UPDATE group_members SET last_msg_id=? WHERE group_id=? AND user_id=? AND last_msg_id<?",
                    {last, groupId, userId, last}).isActive();
}

} // namespace GroupMessageRepository
