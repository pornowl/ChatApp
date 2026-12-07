#include "localstore.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QSqlError>
#include <QStandardPaths>
#include <QDebug>

// %APPDATA%\MyChat\ChatClient：安装目录不可写时也能存消息
// 设了 MYCHAT_DATA_DIR 就用它（便携模式 / 测试用）
static QString dataDir()
{
    QString dir = qEnvironmentVariable("MYCHAT_DATA_DIR");

    if (dir.isEmpty())
        dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    if (dir.isEmpty())
        dir = QCoreApplication::applicationDirPath();

    QDir().mkpath(dir);
    return dir;
}

LocalStore::~LocalStore()
{
    close();
}

QString LocalStore::filePath(qint64 user_id) const
{
    // 每个用户一个库，换账号不会串消息
    return dataDir() + QStringLiteral("/chat_%1.db").arg(user_id);
}

bool LocalStore::open(qint64 user_id)
{
    if (m_open)
        close();

    // 连接名带上实例地址：同一个用户偶尔有两个窗口（比如测试里重建）时不会互相顶掉
    m_connectionName = QStringLiteral("localstore_%1_%2")
                           .arg(user_id)
                           .arg(reinterpret_cast<quintptr>(this), 0, 16);

    // 老版本把库放在 exe 旁边：搬到 AppData 一次，别丢历史
    {
        const QString new_path = filePath(user_id);
        const QString old_path = QCoreApplication::applicationDirPath()
                                 + QStringLiteral("/chat_%1.db").arg(user_id);

        if (!QFile::exists(new_path) && QFile::exists(old_path))
        {
            if (QFile::rename(old_path, new_path))
                qInfo() << "本地消息库已迁移到" << new_path;
            else if (QFile::copy(old_path, new_path))
                QFile::remove(old_path);
        }
    }

    QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_connectionName);
    db.setDatabaseName(filePath(user_id));

    if (!db.open())
    {
        qDebug() << "打开本地消息库失败:" << db.lastError().text();
        QSqlDatabase::removeDatabase(m_connectionName);
        return false;
    }

    // 表结构变了就直接换新库（旧库改名备份），不做 ALTER TABLE
    if (schemaIsOutdated(db))
    {
        const QString old_path = filePath(user_id);
        const QString backup = old_path + QStringLiteral(".bak");

        db.close();
        QFile::remove(backup);
        QFile::rename(old_path, backup);
        qWarning() << "本地消息库结构过旧，已备份为" << backup << "，重新建立";

        if (!db.open())
        {
            qDebug() << "重建本地消息库失败:" << db.lastError().text();
            QSqlDatabase::removeDatabase(m_connectionName);
            return false;
        }
    }

    m_open = true;
    if (!initSchema())
    {
        close();
        return false;
    }
    return true;
}

bool LocalStore::schemaIsOutdated(QSqlDatabase &db) const
{
    // 只看已有的 messages 表：缺 sender_name 就是旧结构
    QSqlQuery q(db);
    if (!q.exec(QStringLiteral("PRAGMA table_info(messages);")))
        return false;

    bool table_exists = false;
    bool has_sender_name = false;
    bool has_kind = false;
    while (q.next())
    {
        table_exists = true;
        const QString col = q.value(1).toString();
        if (col == QStringLiteral("sender_name"))
            has_sender_name = true;
        if (col == QStringLiteral("kind"))
            has_kind = true;
    }

    return table_exists && !(has_sender_name && has_kind);
}

void LocalStore::close()
{
    if (!m_open)
        return;

    {
        QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
        if (db.isOpen())
            db.close();
    }
    QSqlDatabase::removeDatabase(m_connectionName);
    m_open = false;
}

bool LocalStore::initSchema()
{
    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    QSqlQuery q(db);

    const QString convSql =
        "CREATE TABLE IF NOT EXISTS conversations("
        "peer_type INTEGER NOT NULL,"
        "peer_id   INTEGER NOT NULL,"
        "peer_name TEXT NOT NULL DEFAULT '',"
        "last_text TEXT NOT NULL DEFAULT '',"
        "last_time INTEGER NOT NULL DEFAULT 0,"
        "PRIMARY KEY(peer_type, peer_id));";
    if (!q.exec(convSql))
    {
        qCritical() << "创建 conversations 表失败:" << q.lastError().text();
        return false;
    }

    const QString msgSql =
        "CREATE TABLE IF NOT EXISTS messages("
        "local_id  INTEGER PRIMARY KEY AUTOINCREMENT,"
        "peer_type INTEGER NOT NULL,"
        "peer_id   INTEGER NOT NULL,"
        "server_id INTEGER,"
        "is_self   INTEGER NOT NULL,"
        "body      TEXT NOT NULL,"
        "ts        INTEGER NOT NULL,"
        "request_id TEXT,"
        "state     INTEGER NOT NULL DEFAULT 0,"
        "sender_name TEXT NOT NULL DEFAULT '',"
        "kind      INTEGER NOT NULL DEFAULT 0);";
    if (!q.exec(msgSql))
    {
        qCritical() << "创建 messages 表失败:" << q.lastError().text();
        return false;
    }

    if (!q.exec("CREATE INDEX IF NOT EXISTS idx_local_peer ON messages(peer_type, peer_id, ts);"))
    {
        qCritical() << "创建 idx_local_peer 失败:" << q.lastError().text();
        return false;
    }

    // 去重靠 (peer_type, server_id)：单聊和群聊的 msg_id 来自两张不同的表，会撞号
    q.exec("DROP INDEX IF EXISTS idx_local_server;");
    if (!q.exec("CREATE UNIQUE INDEX IF NOT EXISTS idx_local_peer_server "
                "ON messages(peer_type, server_id) WHERE server_id IS NOT NULL;"))
    {
        qCritical() << "创建 idx_local_peer_server 失败:" << q.lastError().text();
        return false;
    }

    return true;
}

bool LocalStore::saveMessage(int peer_type, qint64 peer_id, bool is_self,
                             const QString &body, qint64 ts, qint64 server_id,
                             const QString &sender_name, int kind)
{
    if (!m_open)
        return false;

    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    if (!db.isOpen())
        return false;

    db.transaction();

    // QString() 是 null，绑定进去会变成 NULL；body/sender_name 是 NOT NULL，
    // 撞上 INSERT OR IGNORE 时整行会被静默丢掉，所以统一转成空串再绑
    const QString text  = body.isNull() ? QStringLiteral("") : body;
    const QString sname = sender_name.isNull() ? QStringLiteral("") : sender_name;

    QSqlQuery q(db);
    if (server_id > 0)
    {
        // 同一个 server_id 只入一次
        q.prepare("INSERT OR IGNORE INTO messages(peer_type, peer_id, server_id, is_self, body, ts, sender_name, kind) "
                  "VALUES (?, ?, ?, ?, ?, ?, ?, ?);");
        q.addBindValue(peer_type);
        q.addBindValue(peer_id);
        q.addBindValue(server_id);
        q.addBindValue(is_self ? 1 : 0);
        q.addBindValue(text);
        q.addBindValue(ts);
        q.addBindValue(sname);
        q.addBindValue(kind);
    }
    else
    {
        q.prepare("INSERT INTO messages(peer_type, peer_id, server_id, is_self, body, ts, sender_name, kind) "
                  "VALUES (?, ?, NULL, ?, ?, ?, ?, ?);");
        q.addBindValue(peer_type);
        q.addBindValue(peer_id);
        q.addBindValue(is_self ? 1 : 0);
        q.addBindValue(text);
        q.addBindValue(ts);
        q.addBindValue(sname);
        q.addBindValue(kind);
    }

    if (!q.exec())
    {
        qDebug() << "本地存消息失败:" << q.lastError().text();
        db.rollback();
        return false;
    }

    QSqlQuery conv(db);
    conv.prepare("INSERT INTO conversations(peer_type, peer_id, last_text, last_time) "
                 "VALUES (?, ?, ?, ?) "
                 "ON CONFLICT(peer_type, peer_id) DO UPDATE SET "
                 "  last_text = excluded.last_text, "
                 "  last_time = excluded.last_time "
                 "WHERE excluded.last_time >= conversations.last_time;");
    conv.addBindValue(peer_type);
    conv.addBindValue(peer_id);
    conv.addBindValue(body);
    conv.addBindValue(ts);

    if (!conv.exec())
    {
        qDebug() << "更新会话摘要失败:" << conv.lastError().text();
        db.rollback();
        return false;
    }

    db.commit();
    return true;
}

bool LocalStore::deleteConversation(int peer_type, qint64 peer_id)
{
    if (!m_open)
        return false;

    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    if (!db.isOpen())
        return false;

    db.transaction();

    QSqlQuery msg(db);
    msg.prepare("DELETE FROM messages WHERE peer_type = ? AND peer_id = ?;");
    msg.addBindValue(peer_type);
    msg.addBindValue(peer_id);

    QSqlQuery conv(db);
    conv.prepare("DELETE FROM conversations WHERE peer_type = ? AND peer_id = ?;");
    conv.addBindValue(peer_type);
    conv.addBindValue(peer_id);

    if (!msg.exec() || !conv.exec())
    {
        qDebug() << "删除本地会话失败:" << msg.lastError().text() << conv.lastError().text();
        db.rollback();
        return false;
    }

    return db.commit();
}

bool LocalStore::hasServerMessage(int peer_type, qint64 server_id) const
{
    if (!m_open || server_id <= 0)
        return false;

    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    QSqlQuery q(db);
    q.prepare("SELECT 1 FROM messages WHERE peer_type = ? AND server_id = ? LIMIT 1;");
    q.addBindValue(peer_type);
    q.addBindValue(server_id);
    if (!q.exec())
        return false;
    return q.next();
}

QList<LocalMessage> LocalStore::messages(int peer_type, qint64 peer_id, int limit) const
{
    QList<LocalMessage> result;
    if (!m_open)
        return result;

    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    QSqlQuery q(db);
    q.prepare("SELECT local_id, server_id, is_self, body, ts, request_id, state, sender_name, kind "
              "FROM messages WHERE peer_type = ? AND peer_id = ? "
              "ORDER BY ts ASC, local_id ASC LIMIT ?;");
    q.addBindValue(peer_type);
    q.addBindValue(peer_id);
    q.addBindValue(limit);

    if (!q.exec())
    {
        qDebug() << "读取本地消息失败:" << q.lastError().text();
        return result;
    }

    while (q.next())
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
        result.append(m);
    }
    return result;
}

bool LocalStore::saveOutgoing(int peer_type, qint64 peer_id, const QString &body,
                              qint64 ts, const QString &request_id, int state, int kind)
{
    if (!m_open)
        return false;

    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    if (!db.isOpen())
        return false;

    db.transaction();

    const QString text = body.isNull() ? QStringLiteral("") : body;

    QSqlQuery q(db);
    q.prepare("INSERT INTO messages(peer_type, peer_id, server_id, is_self, body, ts, request_id, state, kind) "
              "VALUES (?, ?, NULL, 1, ?, ?, ?, ?, ?);");
    q.addBindValue(peer_type);
    q.addBindValue(peer_id);
    q.addBindValue(text);
    q.addBindValue(ts);
    q.addBindValue(request_id);
    q.addBindValue(state);
    q.addBindValue(kind);
    if (!q.exec())
    {
        qDebug() << "本地存发送消息失败:" << q.lastError().text();
        db.rollback();
        return false;
    }

    QSqlQuery conv(db);
    conv.prepare("INSERT INTO conversations(peer_type, peer_id, last_text, last_time) "
                 "VALUES (?, ?, ?, ?) "
                 "ON CONFLICT(peer_type, peer_id) DO UPDATE SET "
                 "  last_text = excluded.last_text, last_time = excluded.last_time "
                 "WHERE excluded.last_time >= conversations.last_time;");
    conv.addBindValue(peer_type);
    conv.addBindValue(peer_id);
    conv.addBindValue(text);
    conv.addBindValue(ts);
    if (!conv.exec())
    {
        qDebug() << "更新会话摘要失败:" << conv.lastError().text();
        db.rollback();
        return false;
    }

    db.commit();
    return true;
}

bool LocalStore::markSent(const QString &request_id, qint64 server_id, qint64 ts)
{
    if (!m_open || request_id.isEmpty() || server_id <= 0)
        return false;

    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    QSqlQuery q(db);
    q.prepare("UPDATE messages SET server_id = ?, ts = ?, state = 1 "
              "WHERE request_id = ? AND server_id IS NULL;");
    q.addBindValue(server_id);
    q.addBindValue(ts);
    q.addBindValue(request_id);
    if (!q.exec())
    {
        qDebug() << "标记已发送失败:" << q.lastError().text();
        return false;
    }
    return true;
}

bool LocalStore::markFailed(const QString &request_id)
{
    if (!m_open || request_id.isEmpty())
        return false;

    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    QSqlQuery q(db);
    q.prepare("UPDATE messages SET state = -1 WHERE request_id = ? AND state = 0;");
    q.addBindValue(request_id);
    if (!q.exec())
    {
        qDebug() << "标记发送失败失败:" << q.lastError().text();
        return false;
    }
    return true;
}

bool LocalStore::setState(qint64 server_id, int state)
{
    if (!m_open || server_id <= 0)
        return false;

    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    QSqlQuery q(db);
    q.prepare("UPDATE messages SET state = ? WHERE server_id = ? AND state < ?;");
    q.addBindValue(state);
    q.addBindValue(server_id);
    q.addBindValue(state);
    if (!q.exec())
    {
        qDebug() << "更新消息状态失败:" << q.lastError().text();
        return false;
    }
    return true;
}

QList<LocalConversation> LocalStore::conversations() const
{
    QList<LocalConversation> result;
    if (!m_open)
        return result;

    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    QSqlQuery q(db);
    q.prepare("SELECT peer_type, peer_id, peer_name, last_text, last_time "
              "FROM conversations ORDER BY last_time DESC;");
    if (!q.exec())
    {
        qDebug() << "读取本地会话失败:" << q.lastError().text();
        return result;
    }

    while (q.next())
    {
        LocalConversation c;
        c.peer_type = q.value(0).toInt();
        c.peer_id   = q.value(1).toLongLong();
        c.peer_name = q.value(2).toString();
        c.last_text = q.value(3).toString();
        c.last_time = q.value(4).toLongLong();
        result.append(c);
    }
    return result;
}

bool LocalStore::upsertConversation(int peer_type, qint64 peer_id, const QString &name)
{
    if (!m_open)
        return false;

    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    QSqlQuery q(db);
    q.prepare("INSERT INTO conversations(peer_type, peer_id, peer_name) VALUES (?, ?, ?) "
              "ON CONFLICT(peer_type, peer_id) DO UPDATE SET peer_name = excluded.peer_name;");
    q.addBindValue(peer_type);
    q.addBindValue(peer_id);
    q.addBindValue(name);

    if (!q.exec())
    {
        qDebug() << "保存会话名失败:" << q.lastError().text();
        return false;
    }
    return true;
}
