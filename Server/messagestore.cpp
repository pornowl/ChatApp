#include "messagestore.h"
#include "repositories/sqlhelpers.h"
#include <QUuid>
#include "logger.h"
#include "servermetrics.h"

#include <QSqlDatabase>
#include <QSqlQuery>
#include <QSqlError>
#include <QStringList>
#include <QDebug>

bool MessageStore::init()
{
    QSqlQuery q;

    // from_id / to_id 都是 users.user_id：账号可以改、可以被抢注，id 不会变
    const QString createSql =
        "CREATE TABLE IF NOT EXISTS messages("
        "msg_id INTEGER PRIMARY KEY AUTOINCREMENT,"
        "from_id INTEGER NOT NULL,"
        "to_id INTEGER NOT NULL,"
        "body TEXT NOT NULL,"
        "kind INTEGER NOT NULL DEFAULT 0,"          // 0=文本 1=图片（body 是 base64）
        "created_at INTEGER NOT NULL,"
        "request_id TEXT,"
        "file_name TEXT,"
        "file_size INTEGER NOT NULL DEFAULT 0,"
        "delivered INTEGER NOT NULL DEFAULT 0,"
        "read INTEGER NOT NULL DEFAULT 0,"
        "FOREIGN KEY(from_id) REFERENCES users(user_id),"
        "FOREIGN KEY(to_id) REFERENCES users(user_id));";

    if (!q.exec(createSql))
    {
        LOG_CRITICAL() << "创建 messages 表失败:" << q.lastError().text();
        return false;
    }

    // 旧的 (to_id, delivered) 索引被覆盖索引替代：
    // 多带一个 msg_id，离线补发按 msg_id 排序时不用再额外排序
    if (!q.exec("DROP INDEX IF EXISTS idx_msg_to;"))
    {
        LOG_CRITICAL() << "删除 idx_msg_to 失败:" << q.lastError().text();
        return false;
    }

    if (!q.exec("CREATE INDEX IF NOT EXISTS idx_msg_to_delivered "
                "ON messages(to_id, delivered, msg_id);"))
    {
        LOG_CRITICAL() << "创建 idx_msg_to_delivered 失败:" << q.lastError().text();
        return false;
    }

    // 以后按会话拉历史时会用到
    if (!q.exec("CREATE INDEX IF NOT EXISTS idx_msg_pair ON messages(from_id, to_id, msg_id);"))
    {
        LOG_CRITICAL() << "创建 idx_msg_pair 失败:" << q.lastError().text();
        return false;
    }

    return true;
}

qint64 MessageStore::save(qint64 from_id, qint64 to_id, const QString &body, qint64 created_at, int kind)
{
    return saveOnce({from_id, to_id, body, kind, created_at,
                     QUuid::createUuid().toString(QUuid::WithoutBraces), {}}).messageId;
}

MessageSaveResult MessageStore::saveOnce(const MessageWrite &message)
{
    SqlScope sql_scope(QStringLiteral("message.save"));
    MessageSaveResult result;
    const bool ok = Sql::transaction([&] {
        result = MessageInsert::insertOnce(MessageInsert::Channel::Direct, message);
        return result.status != MessageSaveStatus::Failed;
    });
    return ok ? result : MessageSaveResult{};
}

QList<StoredMessage> MessageStore::undelivered(qint64 to_id, int limit, qint64 after, bool *ok)
{
    if (ok) *ok = false;
    SqlScope sql_scope(QStringLiteral("message.undelivered"));

    QList<StoredMessage> result;

    QSqlQuery q;
    q.prepare("SELECT m.msg_id, m.from_id, m.to_id, m.body, m.created_at, "
              "       u.account, u.nickname, m.kind, m.file_name, m.file_size "
              "FROM messages m JOIN users u ON u.user_id = m.from_id "
              "WHERE m.to_id = ? AND m.delivered = 0 AND m.msg_id > ? "
              "ORDER BY m.msg_id LIMIT ?;");
    q.addBindValue(to_id);
    q.addBindValue(after);
    q.addBindValue(limit);

    if (!q.exec())
    {
        LOG_DEBUG() << "查询离线消息失败:" << q.lastError().text();
        return result;
    }

    while (q.next())
    {
        StoredMessage m;
        m.msg_id        = q.value(0).toLongLong();
        m.from_id       = q.value(1).toLongLong();
        m.to_id         = q.value(2).toLongLong();
        m.body          = q.value(3).toString();
        m.created_at    = q.value(4).toLongLong();
        m.from_account  = q.value(5).toString();
        m.from_nickname = q.value(6).toString();
        m.kind          = q.value(7).toInt();
        m.file_name     = q.value(8).toString();
        m.file_size     = q.value(9).toLongLong();
        result.append(m);
    }

    if (!q.isActive() || q.lastError().isValid())
        return {};
    if (ok) *ok = true;
    return result;
}

bool MessageStore::markDelivered(const QList<qint64> &msg_ids)
{
    SqlScope sql_scope(QStringLiteral("message.mark_delivered"));

    if (msg_ids.isEmpty())
        return true;

    QSqlDatabase db = QSqlDatabase::database();
    if (!db.isOpen())
        return false;

    // 一次事务 + 分批 IN，避免“每条消息一次自动提交”
    db.transaction();

    constexpr int kChunk = 400;
    for (int start = 0; start < msg_ids.size(); start += kChunk)
    {
        const QList<qint64> part = msg_ids.mid(start, kChunk);

        QStringList placeholders;
        for (int i = 0; i < part.size(); ++i)
            placeholders.append(QStringLiteral("?"));

        QSqlQuery q(db);
        q.prepare("UPDATE messages SET delivered = 1 WHERE msg_id IN ("
                  + placeholders.join(QLatin1Char(',')) + ");");
        for (qint64 id : part)
            q.addBindValue(id);

        if (!q.exec())
        {
            LOG_DEBUG() << "批量标记已投递失败:" << q.lastError().text();
            db.rollback();
            return false;
        }
    }

    if (!db.commit())
    {
        LOG_DEBUG() << "提交已投递状态失败:" << db.lastError().text();
        db.rollback();
        return false;
    }

    return true;
}

bool MessageStore::markDelivered(qint64 msg_id)
{
    return markDelivered(QList<qint64>{msg_id});
}

bool MessageStore::markState(qint64 msg_id, int state)
{
    SqlScope sql_scope(QStringLiteral("message.mark_state"));

    QSqlQuery q;
    if (state >= 3)
        q.prepare("UPDATE messages SET delivered = 1, read = 1 WHERE msg_id = ?;");
    else if (state >= 2)
        q.prepare("UPDATE messages SET delivered = 1 WHERE msg_id = ?;");
    else
        return true;    // "已发送"只是发送方客户端的本地状态，服务端不用改

    q.addBindValue(msg_id);
    if (!q.exec())
    {
        LOG_DEBUG() << "更新消息状态失败 msg_id=" << msg_id << ":" << q.lastError().text();
        return false;
    }
    return true;
}

qint64 MessageStore::senderId(qint64 messageId)
{
    QSqlQuery q;
    q.prepare("SELECT from_id FROM messages WHERE msg_id=?");
    q.addBindValue(messageId);
    return q.exec() && q.next() ? q.value(0).toLongLong() : 0;
}

bool MessageStore::acknowledge(qint64 recipient, qint64 id, int state, int *effective)
{
    if (state != 2 && state != 3)
        return false;
    return Sql::transaction([&] {
        auto q = Sql::run("SELECT from_id,delivered,read FROM messages WHERE msg_id=? AND to_id=?",
                          {id, recipient});
        if (!q.next())
            return false;
        const auto sender = q.value(0).toLongLong();
        const int previous = q.value(2).toBool() ? 3 : (q.value(1).toBool() ? 2 : 1);
        q.finish();
        if (effective)
            *effective = qMax(previous, state);
        if (state <= previous)
            return true;
        return markState(id, state) && Sql::run(
            "INSERT INTO pending_receipts(msg_id,sender_id,state) VALUES(?,?,?) "
            "ON CONFLICT(msg_id) DO UPDATE SET state=excluded.state", {id, sender, state}).isActive();
    });
}

QList<Protocol::MessageStatus> MessageStore::receipts(qint64 sender, int limit, qint64 after, bool *ok)
{
    if (ok) *ok = false;
    auto q = Sql::run("SELECT msg_id,state FROM pending_receipts WHERE sender_id=? AND msg_id>? ORDER BY msg_id LIMIT ?",
                      {sender, after, limit});
    QList<Protocol::MessageStatus> result;
    while (q.next())
        result.append({q.value(0).toLongLong(), q.value(1).toInt(), 0, false, true});
    if (!q.isActive() || q.lastError().isValid())
        return {};
    if (ok) *ok = true;
    return result;
}

bool MessageStore::confirmReceipt(qint64 sender, qint64 id, int state)
{
    // 旧送达确认不能删除稍后产生的已读通知。
    return Sql::run("DELETE FROM pending_receipts WHERE sender_id=? AND msg_id=? AND state<=?",
                    {sender, id, state}).isActive();
}
