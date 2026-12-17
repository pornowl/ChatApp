#include "localdatabase.h"
#include "sqltransaction.h"

#include <QDebug>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>

namespace {
bool ensureColumns(QSqlDatabase &db, const QString &table, const QStringList &definitions,
                   bool *changed = nullptr)
{
    // 表名和列定义只来自下方建表代码。
    QSqlQuery q(db);
    if (!q.exec(QStringLiteral("PRAGMA table_info(%1)").arg(table)))
        return false;
    QSet<QString> columns;
    while (q.next())
        columns.insert(q.value(1).toString());
    if (q.lastError().isValid())
        return false;
    q.finish();
    for (const auto &definition : definitions)
    {
        if (columns.contains(definition.section(' ', 0, 0)))
            continue;
        if (changed) *changed = true;
        if (!q.exec(QStringLiteral("ALTER TABLE %1 ADD COLUMN %2").arg(table, definition)))
        {
            qWarning() << "本地数据库补列失败" << q.lastError();
            return false;
        }
    }
    return true;
}

// 在 initSchema 的事务内升级。未读按本地到达顺序记录，不用服务端 ID 或时间戳过滤补发消息。
bool initReadProgress(QSqlDatabase &db)
{
    bool upgrade = false;
    if (!ensureColumns(db, "conversations", {"unread_count INTEGER NOT NULL DEFAULT 0",
                                             "last_read_local_id INTEGER NOT NULL DEFAULT 0"}, &upgrade))
        return false;
    QSqlQuery q(db);
    if (upgrade)
    {
        // 旧库 state=0 的历史记录没有可靠阅读信息，不凭空增加未读数。
        if (!q.exec(R"(
            INSERT INTO conversations(peer_type,peer_id,unread_count,last_read_local_id)
            SELECT peer_type,peer_id,SUM(state=2),MAX(CASE WHEN state=3 THEN local_id ELSE 0 END)
            FROM messages WHERE is_self=0 AND server_id IS NOT NULL AND state IN (2,3)
            GROUP BY peer_type,peer_id
            ON CONFLICT(peer_type,peer_id) DO UPDATE SET
                unread_count=excluded.unread_count,last_read_local_id=excluded.last_read_local_id
        )"))
            return false;
    }
    // 触发器与消息写入共享事务。重复消息的 INSERT ... DO NOTHING 不会触发计数。
    const QStringList statements = {
        "CREATE INDEX IF NOT EXISTS idx_local_unread ON messages(peer_type,peer_id,local_id) "
        "WHERE is_self=0 AND state=2 AND server_id IS NOT NULL",
        "CREATE INDEX IF NOT EXISTS idx_pending_reads ON messages(server_id) WHERE read_pending=1",
        R"(CREATE TRIGGER IF NOT EXISTS local_incoming_insert AFTER INSERT ON messages
           WHEN NEW.is_self=0 AND NEW.server_id IS NOT NULL AND NEW.state IN (2,3)
           BEGIN
             INSERT INTO conversations(peer_type,peer_id,unread_count,last_read_local_id)
             VALUES(NEW.peer_type,NEW.peer_id,NEW.state=2,CASE WHEN NEW.state=3 THEN NEW.local_id ELSE 0 END)
             ON CONFLICT(peer_type,peer_id) DO UPDATE SET
               unread_count=unread_count+excluded.unread_count,
               last_read_local_id=MAX(last_read_local_id,excluded.last_read_local_id);
           END)",
        R"(CREATE TRIGGER IF NOT EXISTS local_incoming_state AFTER UPDATE OF state ON messages
           WHEN NEW.is_self=0 AND NEW.server_id IS NOT NULL AND OLD.state<>NEW.state
           BEGIN
             UPDATE conversations SET
               unread_count=MAX(0,unread_count+(NEW.state=2)-(OLD.state=2)),
               last_read_local_id=CASE WHEN NEW.state=3 THEN MAX(last_read_local_id,NEW.local_id)
                                       ELSE last_read_local_id END
             WHERE peer_type=NEW.peer_type AND peer_id=NEW.peer_id;
           END)",
        R"(CREATE TRIGGER IF NOT EXISTS local_unread_delete AFTER DELETE ON messages
           WHEN OLD.is_self=0 AND OLD.server_id IS NOT NULL AND OLD.state=2
           BEGIN
             UPDATE conversations SET unread_count=MAX(0,unread_count-1)
             WHERE peer_type=OLD.peer_type AND peer_id=OLD.peer_id;
           END)"
    };
    for (const auto &statement : statements)
    {
        if (!q.exec(statement))
        {
            qWarning() << "初始化阅读进度失败" << q.lastError();
            return false;
        }
    }
    return true;
}

bool schemaIsOutdated(QSqlDatabase &db)
{
    // 只看已有的 messages 表：缺 sender_name 或 kind 时沿用旧版备份策略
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

bool initSchema(QSqlDatabase &db)
{
    SqlTransaction transaction(db);
    if (!transaction.started())
        return false;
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
        "sender_id INTEGER NOT NULL DEFAULT 0,"
        "sender_avatar TEXT NOT NULL DEFAULT '',"
        "kind      INTEGER NOT NULL DEFAULT 0,"
        "file_id   TEXT NOT NULL DEFAULT '',"
        "file_downloaded INTEGER NOT NULL DEFAULT 0,"
        "file_path TEXT NOT NULL DEFAULT '');";
    if (!q.exec(msgSql))
    {
        qCritical() << "创建 messages 表失败:" << q.lastError().text();
        return false;
    }

    if (!ensureColumns(db, "messages", {
            "read_pending INTEGER NOT NULL DEFAULT 0",
            "sender_id INTEGER NOT NULL DEFAULT 0",
            "sender_avatar TEXT NOT NULL DEFAULT ''",
            "file_id TEXT NOT NULL DEFAULT ''",
            "file_downloaded INTEGER NOT NULL DEFAULT 0",
            "file_path TEXT NOT NULL DEFAULT ''"}))
        return false;

    {
        // 老版本只在文件消息正文中记录 file_id。
        QSqlQuery legacy(db);
        if (!legacy.exec("SELECT local_id, body FROM messages WHERE kind = 2 AND file_id = '';"))
            return false;
        QSqlQuery upgrade(db);
        upgrade.prepare("UPDATE messages SET file_id = ? WHERE local_id = ?;");
        while (legacy.next())
        {
            const auto meta = QJsonDocument::fromJson(legacy.value(1).toString().toUtf8()).object();
            const auto id = meta.value("id").toString();
            if (id.isEmpty())
                continue;
            upgrade.bindValue(0, id);
            upgrade.bindValue(1, legacy.value(0));
            if (!upgrade.exec())
                return false;
        }
    }

    if (!q.exec("CREATE INDEX IF NOT EXISTS idx_local_peer ON messages(peer_type, peer_id, ts);"))
    {
        qCritical() << "创建 idx_local_peer 失败:" << q.lastError().text();
        return false;
    }

    // 去重靠 (peer_type, server_id)：单聊和群聊的 msg_id 来自两张不同的表，会撞号
    if (!q.exec("DROP INDEX IF EXISTS idx_local_server;"))
        return false;
    if (!q.exec("CREATE UNIQUE INDEX IF NOT EXISTS idx_local_peer_server "
                "ON messages(peer_type, server_id) WHERE server_id IS NOT NULL;"))
    {
        qCritical() << "创建 idx_local_peer_server 失败:" << q.lastError().text();
        return false;
    }

    if (!initReadProgress(db))
        return false;

    const QString profileSql =
        "CREATE TABLE IF NOT EXISTS user_profiles("
        "uid INTEGER PRIMARY KEY,"
        "account TEXT NOT NULL DEFAULT '',"
        "nickname TEXT NOT NULL DEFAULT '',"
        "avatar TEXT NOT NULL DEFAULT '',"
        "signature TEXT NOT NULL DEFAULT '',"
        "online INTEGER NOT NULL DEFAULT 0,"
        "remark TEXT NOT NULL DEFAULT '',"
        "muted INTEGER NOT NULL DEFAULT 0,"
        "blocked INTEGER NOT NULL DEFAULT 0,"
        "updated_at INTEGER NOT NULL DEFAULT 0);";
    if (!q.exec(profileSql))
    {
        qCritical() << "创建 user_profiles 表失败:" << q.lastError().text();
        return false;
    }

    const QString groupInfoSql =
        "CREATE TABLE IF NOT EXISTS group_info("
        "group_id INTEGER PRIMARY KEY,"
        "name TEXT NOT NULL DEFAULT '',"
        "avatar TEXT NOT NULL DEFAULT '',"
        "owner_id INTEGER NOT NULL DEFAULT 0,"
        "member_count INTEGER NOT NULL DEFAULT 0,"
        "profile_version INTEGER NOT NULL DEFAULT 0,"
        "remark TEXT NOT NULL DEFAULT '',"
        "updated_at INTEGER NOT NULL DEFAULT 0);";
    if (!q.exec(groupInfoSql))
    {
        qCritical() << "创建 group_info 表失败:" << q.lastError().text();
        return false;
    }

    if (!ensureColumns(db, "group_info", {"remark TEXT NOT NULL DEFAULT ''",
                                          "avatar TEXT NOT NULL DEFAULT ''"}))
        return false;

    const QString memberSql =
        "CREATE TABLE IF NOT EXISTS group_member_profiles("
        "group_id INTEGER NOT NULL,"
        "user_id  INTEGER NOT NULL,"
        "account  TEXT NOT NULL DEFAULT '',"
        "nickname TEXT NOT NULL DEFAULT '',"
        "avatar   TEXT NOT NULL DEFAULT '',"
        "signature TEXT NOT NULL DEFAULT '',"
        "online   INTEGER NOT NULL DEFAULT 0,"
        "group_nickname TEXT NOT NULL DEFAULT '',"
        "is_owner INTEGER NOT NULL DEFAULT 0,"
        "active   INTEGER NOT NULL DEFAULT 1,"
        "PRIMARY KEY(group_id, user_id));";
    if (!q.exec(memberSql))
    {
        qCritical() << "创建 group_member_profiles 表失败:" << q.lastError().text();
        return false;
    }

    const QString metaSql =
        "CREATE TABLE IF NOT EXISTS group_profile_meta("
        "group_id INTEGER PRIMARY KEY,"
        "version  INTEGER NOT NULL DEFAULT 0);";
    if (!q.exec(metaSql))
    {
        qCritical() << "创建 group_profile_meta 表失败:" << q.lastError().text();
        return false;
    }

    return transaction.commit();
}
} // namespace

LocalDatabase::~LocalDatabase()
{
    close();
}

void LocalDatabase::close()
{
    if (m_name.isEmpty())
        return;
    m_db.close();
    m_db = QSqlDatabase();
    QSqlDatabase::removeDatabase(m_name);
    m_name.clear();
}

bool LocalDatabase::open(const QString &path)
{
    close();
    m_name = QStringLiteral("localstore_") + QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_name);
    m_db.setDatabaseName(path);
    if (!m_db.open())
    {
        qWarning() << "打开本地消息库失败" << m_db.lastError();
        close();
        return false;
    }

    if (schemaIsOutdated(m_db))
    {
        m_db.close();
        QString backup = path + QStringLiteral(".bak");
        if (QFile::exists(backup))
            backup += "." + QUuid::createUuid().toString(QUuid::WithoutBraces);
        if (!QFile::rename(path, backup))
        {
            qWarning() << "无法备份旧库，取消重建" << path;
            close();
            return false;
        }
        qWarning() << "旧库已备份到" << backup;
        if (!m_db.open())
        {
            close();
            return false;
        }
    }

    if (initSchema(m_db))
        return true;
    close();
    return false;
}
