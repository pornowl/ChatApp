#include "messagerepository.h"
#include "sqltransaction.h"

#include <QDebug>
#include <QSqlError>
#include <QSqlQuery>
#include <QJsonDocument>
#include <QJsonObject>

bool MessageRepository::saveMessage(int peer_type, qint64 peer_id, bool is_self,
                             const QString &body, qint64 ts, qint64 server_id,
                             const QString &sender_name, int kind,
                             int state, qint64 sender_id,
                             const QString &sender_avatar)
{
    LocalMessage m;
    m.is_self = is_self;
    m.body = body;
    m.ts = ts;
    m.server_id = server_id;
    m.sender_name = sender_name;
    m.kind = kind;
    m.state = state;
    m.sender_id = sender_id;
    m.sender_avatar = sender_avatar;
    return save(peer_type, peer_id, m);
}

bool MessageRepository::saveOutgoing(int peer_type, qint64 peer_id, const QString &body,
                              qint64 ts, const QString &request_id, int state, int kind)
{
    LocalMessage m;
    m.is_self = true;
    m.body = body;
    m.ts = ts;
    m.request_id = request_id;
    m.state = state;
    m.kind = kind;
    return save(peer_type, peer_id, m);
}

bool MessageRepository::save(int peer_type, qint64 peer_id, const LocalMessage &m)
{
    if (!isOpen())
        return false;
    auto db = m_database.connection();
    SqlTransaction transaction(db);
    return transaction.started() && insertMessage(peer_type, peer_id, m) && transaction.commit();
}

bool MessageRepository::saveLoopback(qint64 peer, const LocalMessage &message)
{
    if (!isOpen())
        return false;
    auto db = m_database.connection();
    SqlTransaction transaction(db);
    LocalMessage echo = message;
    echo.is_self = false;
    echo.state = 0;
    return transaction.started() && insertMessage(0, peer, message)
        && insertMessage(0, peer, echo) && transaction.commit();
}

bool MessageRepository::insertMessage(int peer_type, qint64 peer_id, const LocalMessage &m)
{
    auto db = m_database.connection();
    QString fileId = QStringLiteral("");
    if (m.kind == 2)
    {
        const auto meta = QJsonDocument::fromJson(m.body.toUtf8()).object();
        fileId = meta.value("id").toString(QStringLiteral(""));
    }

    // 仅忽略相同类型的重复服务端 ID，其他约束错误应交给调用者处理。
    QSqlQuery q(db);
    q.prepare("INSERT INTO messages(peer_type, peer_id, server_id, is_self, body, ts, "
              "request_id, state, sender_name, sender_id, sender_avatar, kind, file_id) "
              "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?) "
              "ON CONFLICT(peer_type, server_id) WHERE server_id IS NOT NULL DO NOTHING;");
    q.addBindValue(peer_type);
    q.addBindValue(peer_id);
    q.addBindValue(m.server_id > 0 ? QVariant(m.server_id) : QVariant());
    q.addBindValue(m.is_self ? 1 : 0);
    const QString text = m.body.isNull() ? QStringLiteral("") : m.body;
    q.addBindValue(text);
    q.addBindValue(m.ts);
    q.addBindValue(m.is_self && m.server_id <= 0 ? m.request_id : QString());
    q.addBindValue(m.state);
    q.addBindValue(m.sender_name.isNull() ? QStringLiteral("") : m.sender_name);
    q.addBindValue(m.sender_id);
    q.addBindValue(m.sender_avatar.isNull() ? QStringLiteral("") : m.sender_avatar);
    q.addBindValue(m.kind);
    q.addBindValue(fileId);
    if (!q.exec())
    {
        qWarning() << "本地消息写入失败" << q.lastError();
        return false;
    }
    if (q.numRowsAffected() == 0)
        return true;

    // 消息与会话摘要必须在同一连接的同一事务中写入。
    QSqlQuery conv(db);
    conv.prepare("INSERT INTO conversations(peer_type, peer_id, last_text, last_time) "
                 "VALUES (?, ?, ?, ?) "
                 "ON CONFLICT(peer_type, peer_id) DO UPDATE SET "
                 "  last_text = excluded.last_text, "
                 "  last_time = excluded.last_time "
                 "WHERE excluded.last_time >= conversations.last_time;");
    conv.addBindValue(peer_type);
    conv.addBindValue(peer_id);
    conv.addBindValue(text);
    conv.addBindValue(m.ts);

    if (!conv.exec())
    {
        qDebug() << "更新会话摘要失败:" << conv.lastError().text();
        return false;
    }

    return true;
}

bool MessageRepository::hasServerMessage(int peer_type, qint64 server_id) const
{
    if (!isOpen() || server_id <= 0)
        return false;

    QSqlDatabase db = m_database.connection();
    QSqlQuery q(db);
    q.prepare("SELECT 1 FROM messages WHERE peer_type = ? AND server_id = ? LIMIT 1;");
    q.addBindValue(peer_type);
    q.addBindValue(server_id);
    if (!q.exec())
        return false;
    return q.next();
}

bool MessageRepository::markFileDownloaded(const QString &file_id, const QString &file_path)
{
    if (!isOpen() || file_id.isEmpty())
        return false;

    QSqlDatabase db = m_database.connection();

    QSqlQuery q(db);
    q.prepare(QStringLiteral(
        "UPDATE messages SET file_downloaded = 1, file_path = ? WHERE file_id = ?;"));
    q.addBindValue(file_path);
    q.addBindValue(file_id);
    if (!q.exec())
    {
        qDebug() << "保存文件下载状态失败:" << q.lastError().text();
        return false;
    }
    return true;
}

bool MessageRepository::clearFileDownloaded(const QString &file_id)
{
    if (!isOpen() || file_id.isEmpty())
        return false;

    QSqlDatabase db = m_database.connection();

    QSqlQuery q(db);
    q.prepare(QStringLiteral(
        "UPDATE messages SET file_downloaded = 0, file_path = '' WHERE file_id = ?;"));
    q.addBindValue(file_id);
    if (!q.exec())
    {
        qDebug() << "清除文件下载状态失败:" << q.lastError().text();
        return false;
    }
    return true;
}

static const QString messageColumns = QStringLiteral(
    "local_id, server_id, is_self, body, ts, request_id, state, sender_name, kind, "
    "sender_id, sender_avatar, file_id, file_downloaded, file_path");

static LocalMessage readLocalMessage(const QSqlQuery &q)
{
    LocalMessage m;
    m.local_id   = q.value(0).toLongLong();
    m.server_id  = q.value(1).toLongLong();
    m.is_self    = q.value(2).toInt() != 0;
    m.body       = q.value(3).toString();
    m.ts         = q.value(4).toLongLong();
    m.request_id = q.value(5).toString();
    m.state      = q.value(6).toInt();
    m.sender_name = q.value(7).toString();
    m.kind        = q.value(8).toInt();
    m.sender_id   = q.value(9).toLongLong();
    m.sender_avatar = q.value(10).toString();
    m.file_id     = q.value(11).toString();
    m.file_downloaded = q.value(12).toInt() != 0;
    m.file_path   = q.value(13).toString();
    return m;
}

QList<LocalMessage> MessageRepository::messages(int peer_type, qint64 peer_id, int limit, bool *ok) const
{
    if (ok) *ok = false;
    QList<LocalMessage> result;
    if (!isOpen() || limit <= 0)
        return result;

    QSqlDatabase db = m_database.connection();
    QSqlQuery q(db);
    // 先按时间倒序取“最近 limit 条”，再翻回升序返回。
    // 不能直接 ORDER BY ts ASC LIMIT：那样超过 limit 后新发的消息反而会被截掉，
    // 切换会话重新加载时会看不到刚发出的消息。
    q.prepare(QStringLiteral("SELECT %1 FROM (SELECT %1 FROM messages "
                             "WHERE peer_type = ? AND peer_id = ? "
                             "ORDER BY ts DESC, local_id DESC LIMIT ?) "
                             "ORDER BY ts ASC, local_id ASC;").arg(messageColumns));
    q.addBindValue(peer_type);
    q.addBindValue(peer_id);
    q.addBindValue(limit);

    if (!q.exec())
    {
        qDebug() << "读取本地消息失败:" << q.lastError().text();
        return result;
    }

    while (q.next())
        result.append(readLocalMessage(q));
    if (!q.isActive() || q.lastError().isValid())
        return {};
    if (ok) *ok = true;
    return result;
}

QList<LocalMessage> MessageRepository::messagesAround(int peer_type, qint64 peer_id,
                                               qint64 focus_local_id, int limit, bool *ok) const
{
    if (ok) *ok = false;
    QList<LocalMessage> result;
    if (!isOpen() || focus_local_id <= 0 || limit <= 0)
        return result;

    QSqlDatabase db = m_database.connection();
    if (!db.isOpen())
        return result;

    // 先定位焦点消息自己的时间戳，前后两段都按 (ts, local_id) 排序
    qint64 focus_ts = 0;
    {
        QSqlQuery q(db);
        q.prepare("SELECT ts FROM messages WHERE peer_type = ? AND peer_id = ? AND local_id = ?;");
        q.addBindValue(peer_type);
        q.addBindValue(peer_id);
        q.addBindValue(focus_local_id);
        if (!q.exec())
            return {};
        if (!q.next())
        {
            if (ok) *ok = !q.lastError().isValid();
            return {};
        }
        focus_ts = q.value(0).toLongLong();
    }

    const int before = limit / 2 + 1;   // 包含焦点消息本身
    const int after = qMax(0, limit - before);

    // 焦点以及之前的消息（取最近的 before 条，再翻回升序）
    {
        QSqlQuery q(db);
        q.prepare(QStringLiteral(
            "SELECT %1 FROM messages "
            "WHERE peer_type = ? AND peer_id = ? "
            "  AND (ts < ? OR (ts = ? AND local_id <= ?)) "
            "ORDER BY ts DESC, local_id DESC LIMIT ?;").arg(messageColumns));
        q.addBindValue(peer_type);
        q.addBindValue(peer_id);
        q.addBindValue(focus_ts);
        q.addBindValue(focus_ts);
        q.addBindValue(focus_local_id);
        q.addBindValue(before);
        if (!q.exec())
        {
            qDebug() << "读取焦点消息之前的本地消息失败:" << q.lastError().text();
            return result;
        }
        while (q.next())
            result.prepend(readLocalMessage(q));
        if (q.lastError().isValid())
            return {};
    }

    // 焦点之后的消息
    if (after > 0)
    {
        QSqlQuery q(db);
        q.prepare(QStringLiteral(
            "SELECT %1 FROM messages "
            "WHERE peer_type = ? AND peer_id = ? "
            "  AND (ts > ? OR (ts = ? AND local_id > ?)) "
            "ORDER BY ts ASC, local_id ASC LIMIT ?;").arg(messageColumns));
        q.addBindValue(peer_type);
        q.addBindValue(peer_id);
        q.addBindValue(focus_ts);
        q.addBindValue(focus_ts);
        q.addBindValue(focus_local_id);
        q.addBindValue(after);
        if (!q.exec())
        {
            qDebug() << "读取焦点消息之后的本地消息失败:" << q.lastError().text();
            return result;
        }
        while (q.next())
            result.append(readLocalMessage(q));
        if (q.lastError().isValid())
            return {};
    }

    if (ok) *ok = true;
    return result;
}

QList<LocalSearchResult> MessageRepository::searchMessages(const QString &keyword, int limit) const
{
    QList<LocalSearchResult> result;
    const QString key = keyword.trimmed();
    if (!isOpen() || key.isEmpty() || limit <= 0)
        return result;

    QSqlDatabase db = m_database.connection();
    if (!db.isOpen())
        return result;

    // LIKE 里的通配符要转义，用户输入的 % _ ! 按普通字符匹配
    QString pattern = key;
    pattern.replace(QStringLiteral("!"), QStringLiteral("!!"));
    pattern.replace(QStringLiteral("%"), QStringLiteral("!%"));
    pattern.replace(QStringLiteral("_"), QStringLiteral("!_"));
    pattern = QStringLiteral("%") + pattern + QStringLiteral("%");

    // 只搜文本消息：图片 base64 / 文件 JSON 存的是元数据，不作为摘要展示
    QSqlQuery q(db);
    q.prepare(QStringLiteral(
        "SELECT m.local_id, m.peer_type, m.peer_id, m.body, m.ts, m.kind, "
        "       COALESCE(c.peer_name, '') "
        "FROM messages m "
        "LEFT JOIN conversations c "
        "  ON c.peer_type = m.peer_type AND c.peer_id = m.peer_id "
        "WHERE m.kind = 0 AND m.body LIKE ? ESCAPE '!' "
        "ORDER BY m.ts DESC, m.local_id DESC LIMIT ?;"));
    q.addBindValue(pattern);
    q.addBindValue(limit);

    if (!q.exec())
    {
        qDebug() << "搜索本地消息失败:" << q.lastError().text();
        return result;
    }

    while (q.next())
    {
        LocalSearchResult r;
        r.local_id  = q.value(0).toLongLong();
        r.peer_type = q.value(1).toInt();
        r.peer_id   = q.value(2).toLongLong();
        r.body      = q.value(3).toString();
        r.ts        = q.value(4).toLongLong();
        r.kind      = q.value(5).toInt();
        r.peer_name = q.value(6).toString();
        result.append(r);
    }
    return result;
}

bool MessageRepository::markSent(const QString &request_id, qint64 server_id, qint64 ts)
{
    if (!isOpen() || request_id.isEmpty() || server_id <= 0)
        return false;

    QSqlDatabase db = m_database.connection();
    QSqlQuery q(db);
    q.prepare("UPDATE messages SET server_id = ?, ts = ?, state = 1 "
              "WHERE request_id = ? AND server_id IS NULL AND is_self=1 AND state IN (-1,0);");
    q.addBindValue(server_id);
    q.addBindValue(ts);
    q.addBindValue(request_id);
    if (!q.exec())
    {
        qDebug() << "标记已发送失败:" << q.lastError().text();
        return false;
    }
    return q.numRowsAffected() == 1;
}

bool MessageRepository::markFailed(const QString &request_id)
{
    if (!isOpen() || request_id.isEmpty())
        return false;

    QSqlDatabase db = m_database.connection();
    QSqlQuery q(db);
    q.prepare("UPDATE messages SET state = -1 WHERE request_id = ? AND state = 0;");
    q.addBindValue(request_id);
    if (!q.exec())
    {
        qDebug() << "更新发送失败状态出错:" << q.lastError().text();
        return false;
    }
    return q.numRowsAffected() == 1;
}

bool MessageRepository::setState(int peer_type, qint64 server_id, int state)
{
    if (!isOpen() || server_id <= 0)
        return false;

    QSqlDatabase db = m_database.connection();
    QSqlQuery q(db);
    q.prepare("UPDATE messages SET state = ?, "
              "read_pending = CASE WHEN is_self=0 AND peer_type=0 AND ?=3 THEN 1 ELSE read_pending END "
              "WHERE peer_type = ? AND server_id = ? AND state < ?;");
    q.addBindValue(state);
    q.addBindValue(state);
    q.addBindValue(peer_type);
    q.addBindValue(server_id);
    q.addBindValue(state);
    if (!q.exec())
    {
        qDebug() << "更新消息状态失败:" << q.lastError().text();
        return false;
    }
    return true;
}

QList<MessageRepository::Outgoing> MessageRepository::pendingOutgoing(bool *ok) const
{
    if (ok) *ok = false;
    QList<Outgoing> result;
    if (!isOpen())
        return result;
    QSqlQuery q(m_database.connection());
    if (q.exec("SELECT " + messageColumns + ",peer_type,peer_id FROM messages "
               "WHERE is_self=1 AND state=0 AND server_id IS NULL AND length(request_id)>0 ORDER BY local_id"))
        while (q.next())
            result.append({q.value(14).toInt(), q.value(15).toLongLong(), readLocalMessage(q)});
    if (!q.isActive() || q.lastError().isValid())
        return {};
    if (ok) *ok = true;
    return result;
}

QList<qint64> MessageRepository::pendingReads(bool *ok) const
{
    if (ok) *ok = false;
    QList<qint64> result;
    if (!isOpen())
        return result;
    QSqlQuery q(m_database.connection());
    if (q.exec("SELECT server_id FROM messages WHERE read_pending=1 ORDER BY server_id"))
        while (q.next())
            result.append(q.value(0).toLongLong());
    if (!q.isActive() || q.lastError().isValid())
        return {};
    if (ok) *ok = true;
    return result;
}

bool MessageRepository::confirmRead(qint64 id)
{
    if (!isOpen())
        return false;
    QSqlQuery q(m_database.connection());
    q.prepare("UPDATE messages SET read_pending=0 WHERE peer_type=0 AND is_self=0 AND server_id=?");
    q.addBindValue(id);
    return q.exec();
}

std::optional<int> MessageRepository::storedState(int type, qint64 id, bool self, bool *ok) const
{
    if (ok) *ok = false;
    if (!isOpen() || id <= 0)
        return {};
    QSqlQuery q(m_database.connection());
    q.prepare("SELECT state FROM messages WHERE peer_type=? AND server_id=? AND is_self=?");
    q.addBindValue(type);
    q.addBindValue(id);
    q.addBindValue(int(self));
    if (!q.exec())
        return {};
    const bool found = q.next();
    if (ok) *ok = !q.lastError().isValid();
    if (!found)
        return {};
    return q.value(0).toInt();
}

std::optional<int> MessageRepository::unreadCount(int type, qint64 peer) const
{
    if (!isOpen())
        return std::nullopt;
    QSqlQuery q(m_database.connection());
    q.prepare("SELECT COALESCE((SELECT unread_count FROM conversations WHERE peer_type=? AND peer_id=?),0)");
    q.addBindValue(type);
    q.addBindValue(peer);
    if (!q.exec() || !q.next())
        return std::nullopt;
    return q.value(0).toInt();
}

std::optional<QList<qint64>> MessageRepository::markConversationRead(int type, qint64 peer)
{
    const auto count = unreadCount(type, peer);
    if (!count)
        return std::nullopt;
    QList<qint64> receipts;
    if (*count == 0)
        return receipts;

    auto db = m_database.connection();
    SqlTransaction transaction(db);
    if (!transaction.started())
        return std::nullopt;
    QSqlQuery q(db);
    // 群聊仅更新本地进度。私聊回执和已读状态必须在同一事务落库。
    q.prepare("UPDATE messages SET state=3,read_pending=(peer_type=0) "
              "WHERE peer_type=? AND peer_id=? AND is_self=0 AND state=2 AND server_id IS NOT NULL "
              "RETURNING server_id");
    q.addBindValue(type);
    q.addBindValue(peer);
    if (!q.exec())
        return std::nullopt;
    while (q.next())
        if (type == 0)
            receipts.append(q.value(0).toLongLong());
    if (q.lastError().isValid())
        return std::nullopt;
    q.finish();
    if (!transaction.commit())
        return std::nullopt;
    return receipts;
}

QList<MessageRepository::Unread> MessageRepository::unreadCounts(bool *ok) const
{
    if (ok) *ok = false;
    QList<Unread> result;
    if (!isOpen())
        return result;
    QSqlQuery q(m_database.connection());
    if (q.exec("SELECT peer_type,peer_id,unread_count FROM conversations WHERE unread_count>0"))
        while (q.next())
            result.append({q.value(0).toInt(), q.value(1).toLongLong(), q.value(2).toInt()});
    if (!q.isActive() || q.lastError().isValid())
        return {};
    if (ok) *ok = true;
    return result;
}

QList<qint64> MessageRepository::unreadIds(int type, qint64 peer, bool *ok) const
{
    if (ok) *ok = false;
    QList<qint64> result;
    if (!isOpen())
        return result;
    QSqlQuery q(m_database.connection());
    q.prepare("SELECT server_id FROM messages WHERE peer_type=? AND peer_id=? AND is_self=0 "
              "AND state=2 AND server_id IS NOT NULL ORDER BY server_id");
    q.addBindValue(type);
    q.addBindValue(peer);
    if (q.exec())
        while (q.next())
            result.append(q.value(0).toLongLong());
    if (!q.isActive() || q.lastError().isValid())
        return {};
    if (ok) *ok = true;
    return result;
}

bool MessageRepository::hasRequest(const QString &request, bool *ok) const
{
    if (ok) *ok = false;
    if (!isOpen())
        return false;
    QSqlQuery q(m_database.connection());
    q.prepare("SELECT 1 FROM messages WHERE is_self=1 AND request_id=?");
    q.addBindValue(request);
    if (!q.exec())
        return false;
    const bool found = q.next();
    if (ok) *ok = !q.lastError().isValid();
    return found;
}
