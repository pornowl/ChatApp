#include "messageinsert.h"
#include "sqlhelpers.h"

MessageSaveResult MessageInsert::insertOnce(Channel channel, const MessageWrite &m)
{
    if (m.requestId.trimmed().isEmpty())
        return {};

    const bool group = channel == Channel::Group;
    const auto table = group ? QStringLiteral("group_messages") : QStringLiteral("messages");
    const auto target = group ? QStringLiteral("group_id") : QStringLiteral("to_id");
    const auto insert = QStringLiteral(
        "INSERT INTO %1(from_id,%2,body,kind,created_at,request_id,file_name,file_size) "
        "VALUES(?,?,?,?,?,?,?,?) ON CONFLICT(from_id,request_id) DO NOTHING").arg(table, target);
    auto query = Sql::run(insert, {m.senderId, m.targetId, m.body, m.kind, m.createdAt,
                                   m.requestId, m.fileName, m.fileSize});
    if (!query.isActive())
        return {};

    if (query.numRowsAffected() == 1)
    {
        const auto id = query.lastInsertId().toLongLong();
        if (id <= 0)
            return {};
        return {MessageSaveStatus::Inserted, id, m.createdAt};
    }

    // 冲突时 lastInsertId 可能属于另一条消息，按原请求读取首次提交的结果。
    auto saved = Sql::run(QStringLiteral(
        "SELECT msg_id,created_at,%2,body,kind,file_name,file_size FROM %1 "
        "WHERE from_id=? AND request_id=?").arg(table, target), {m.senderId, m.requestId});
    if (!saved.next())
        return {};
    if (saved.value(2).toLongLong() != m.targetId || saved.value(3).toString() != m.body
        || saved.value(4).toInt() != m.kind || saved.value(5).toString() != m.fileName
        || saved.value(6).toLongLong() != m.fileSize)
        return {MessageSaveStatus::Conflict};

    return {MessageSaveStatus::Duplicate, saved.value(0).toLongLong(), saved.value(1).toLongLong()};
}
