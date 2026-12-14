#include "localstore.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QSqlError>
#include <QRegularExpression>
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

static QString safePathPart(const QString &value)
{
    QString part = value;
    part.replace(QRegularExpression(QStringLiteral("[\\\\/:*?\"<>|\\x00-\\x1f]")),
                 QStringLiteral("_"));
    part.remove(QStringLiteral(".."));
    part = part.trimmed();
    return part;
}

QString LocalStore::downloadDirectory()
{
    const QString dir = dataDir() + QStringLiteral("/Download");
    QDir().mkpath(dir);
    return dir;
}

QString LocalStore::downloadFilePath(const QString &file_id, const QString &file_name)
{
    QString name = safePathPart(QFileInfo(file_name).fileName());
    if (name.isEmpty())
        name = QStringLiteral("download.bin");

    const QString id = safePathPart(file_id);
    const QString prefix = id.isEmpty() ? QString() : id + QStringLiteral("_");
    return downloadDirectory() + QStringLiteral("/") + prefix + name;
}

LocalStore::~LocalStore()
{
    close();
}

QString LocalStore::filePath(qint64 uid) const
{
    // 每个 uid 一个账号目录；账号改名不影响目录
    return dataDir() + QStringLiteral("/accounts/%1/account.db").arg(uid);
}

bool LocalStore::open(qint64 uid)
{
    if (m_open)
        close();

    QDir().mkpath(dataDir() + QStringLiteral("/accounts/%1").arg(uid));
    downloadDirectory();

    // 连接名带上实例地址：同一个用户偶尔有两个窗口（比如测试里重建）时不会互相顶掉
    m_connectionName = QStringLiteral("localstore_%1_%2")
                           .arg(uid)
                           .arg(reinterpret_cast<quintptr>(this), 0, 16);

    QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_connectionName);
    db.setDatabaseName(filePath(uid));

    if (!db.open())
    {
        qDebug() << "打开本地消息库失败:" << db.lastError().text();
        QSqlDatabase::removeDatabase(m_connectionName);
        return false;
    }

    // 表结构变了就直接换新库（旧库改名备份），不做 ALTER TABLE
    if (schemaIsOutdated(db))
    {
        const QString old_path = filePath(uid);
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

bool LocalStore::saveAccountInfo(qint64 uid, const QString &account,
                                 const QString &nickname, const QString &avatar,
                                 const QString &signature)
{
    if (uid <= 0)
        return false;

    const QString dir = dataDir() + QStringLiteral("/accounts/%1").arg(uid);
    QDir().mkpath(dir);

    QJsonObject obj;
    obj[QStringLiteral("schema_version")] = 1;
    obj[QStringLiteral("uid")] = static_cast<double>(uid);
    obj[QStringLiteral("account")] = account;
    obj[QStringLiteral("nickname")] = nickname;
    obj[QStringLiteral("avatar")] = avatar;
    obj[QStringLiteral("signature")] = signature;
    obj[QStringLiteral("updated_at")] = static_cast<double>(QDateTime::currentMSecsSinceEpoch());

    QSaveFile file(dir + QStringLiteral("/account.json"));
    if (!file.open(QIODevice::WriteOnly))
        return false;
    file.write(QJsonDocument(obj).toJson(QJsonDocument::Compact));
    return file.commit();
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

    // 旧本地库补列：保留历史消息，不做整库重建
    {
        QSqlQuery info(db);
        bool has_sender_id = false;
        bool has_sender_avatar = false;
        bool has_file_id = false;
        bool has_file_downloaded = false;
        bool has_file_path = false;
        if (info.exec(QStringLiteral("PRAGMA table_info(messages);")))
        {
            while (info.next())
            {
                const QString col = info.value(1).toString();
                if (col == QStringLiteral("sender_id"))
                    has_sender_id = true;
                if (col == QStringLiteral("sender_avatar"))
                    has_sender_avatar = true;
                if (col == QStringLiteral("file_id"))
                    has_file_id = true;
                if (col == QStringLiteral("file_downloaded"))
                    has_file_downloaded = true;
                if (col == QStringLiteral("file_path"))
                    has_file_path = true;
            }
        }

        if (!has_sender_id
            && !q.exec(QStringLiteral("ALTER TABLE messages ADD COLUMN sender_id INTEGER NOT NULL DEFAULT 0;")))
        {
            qWarning() << "补充 sender_id 列失败:" << q.lastError().text();
        }
        if (!has_sender_avatar
            && !q.exec(QStringLiteral("ALTER TABLE messages ADD COLUMN sender_avatar TEXT NOT NULL DEFAULT '';")))
        {
            qWarning() << "补充 sender_avatar 列失败:" << q.lastError().text();
        }
        if (!has_file_id
            && !q.exec(QStringLiteral("ALTER TABLE messages ADD COLUMN file_id TEXT NOT NULL DEFAULT '';")))
        {
            qWarning() << "补充 file_id 列失败:" << q.lastError().text();
        }
        if (!has_file_downloaded
            && !q.exec(QStringLiteral("ALTER TABLE messages ADD COLUMN file_downloaded INTEGER NOT NULL DEFAULT 0;")))
        {
            qWarning() << "补充 file_downloaded 列失败:" << q.lastError().text();
        }
        if (!has_file_path
            && !q.exec(QStringLiteral("ALTER TABLE messages ADD COLUMN file_path TEXT NOT NULL DEFAULT '';")))
        {
            qWarning() << "补充 file_path 列失败:" << q.lastError().text();
        }

        // 旧文件消息的 file_id 在 body JSON 里，补齐后才能按文件 id 更新下载状态。
        QSqlQuery legacy(db);
        if (legacy.exec(QStringLiteral(
                "SELECT local_id, body FROM messages WHERE kind = 2 AND file_id = '';")))
        {
            while (legacy.next())
            {
                const QJsonDocument doc = QJsonDocument::fromJson(legacy.value(1).toString().toUtf8());
                if (!doc.isObject())
                    continue;
                const QString fid = doc.object().value(QStringLiteral("id")).toString();
                if (fid.isEmpty())
                    continue;
                QSqlQuery upgrade(db);
                upgrade.prepare(QStringLiteral(
                    "UPDATE messages SET file_id = ? WHERE local_id = ?;"));
                upgrade.addBindValue(fid);
                upgrade.addBindValue(legacy.value(0).toLongLong());
                upgrade.exec();
            }
        }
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

    {
        QSqlQuery info(db);
        bool has_remark = false;
        if (info.exec(QStringLiteral("PRAGMA table_info(group_info);")))
        {
            while (info.next())
                if (info.value(1).toString() == QStringLiteral("remark"))
                    has_remark = true;
        }
        if (!has_remark
            && !q.exec(QStringLiteral("ALTER TABLE group_info ADD COLUMN remark TEXT NOT NULL DEFAULT '';")))
            qWarning() << "group_info 添加 remark 字段失败:" << q.lastError().text();
    }
    {
        QSqlQuery info(db);
        bool has_avatar = false;
        if (info.exec(QStringLiteral("PRAGMA table_info(group_info);")))
        {
            while (info.next())
                if (info.value(1).toString() == QStringLiteral("avatar"))
                    has_avatar = true;
        }
        if (!has_avatar
            && !q.exec(QStringLiteral("ALTER TABLE group_info ADD COLUMN avatar TEXT NOT NULL DEFAULT '';")))
            qWarning() << "group_info 添加 avatar 字段失败:" << q.lastError().text();
    }

    const QString systemSql =
        "CREATE TABLE IF NOT EXISTS system_messages("
        "id INTEGER PRIMARY KEY AUTOINCREMENT,"
        "kind TEXT NOT NULL DEFAULT '',"
        "from_id INTEGER NOT NULL DEFAULT 0,"
        "title TEXT NOT NULL DEFAULT '',"
        "body TEXT NOT NULL DEFAULT '',"
        "ts INTEGER NOT NULL DEFAULT 0,"
        "is_read INTEGER NOT NULL DEFAULT 0);";
    if (!q.exec(systemSql))
    {
        qCritical() << "创建 system_messages 表失败:" << q.lastError().text();
        return false;
    }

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

    return true;
}

bool LocalStore::saveMessage(int peer_type, qint64 peer_id, bool is_self,
                             const QString &body, qint64 ts, qint64 server_id,
                             const QString &sender_name, int kind,
                             int state, qint64 sender_id,
                             const QString &sender_avatar)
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
    const QString savatar = sender_avatar.isNull() ? QStringLiteral("") : sender_avatar;
    QString file_id;
    if (kind == 2)
    {
        const QJsonDocument doc = QJsonDocument::fromJson(text.toUtf8());
        if (doc.isObject())
            file_id = doc.object().value(QStringLiteral("id")).toString();
    }
    // file_id 列是 NOT NULL：文本消息没有文件 id，QString() 直接绑定会变成 NULL，
    // INSERT OR IGNORE 会因此静默丢掉整条消息，所以同样要转成空串
    const QString fid = file_id.isNull() ? QStringLiteral("") : file_id;

    QSqlQuery q(db);
    if (server_id > 0)
    {
        // 同一个 server_id 只入一次
        q.prepare("INSERT OR IGNORE INTO messages(peer_type, peer_id, server_id, is_self, body, ts, state, sender_name, sender_id, sender_avatar, kind, file_id) "
                  "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?);");
        q.addBindValue(peer_type);
        q.addBindValue(peer_id);
        q.addBindValue(server_id);
        q.addBindValue(is_self ? 1 : 0);
        q.addBindValue(text);
        q.addBindValue(ts);
        q.addBindValue(state);
        q.addBindValue(sname);
        q.addBindValue(sender_id);
        q.addBindValue(savatar);
        q.addBindValue(kind);
        q.addBindValue(fid);
    }
    else
    {
        q.prepare("INSERT INTO messages(peer_type, peer_id, server_id, is_self, body, ts, state, sender_name, sender_id, sender_avatar, kind, file_id) "
                  "VALUES (?, ?, NULL, ?, ?, ?, ?, ?, ?, ?, ?, ?);");
        q.addBindValue(peer_type);
        q.addBindValue(peer_id);
        q.addBindValue(is_self ? 1 : 0);
        q.addBindValue(text);
        q.addBindValue(ts);
        q.addBindValue(state);
        q.addBindValue(sname);
        q.addBindValue(sender_id);
        q.addBindValue(savatar);
        q.addBindValue(kind);
        q.addBindValue(fid);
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

bool LocalStore::markFileDownloaded(const QString &file_id, const QString &file_path)
{
    if (!m_open || file_id.isEmpty())
        return false;

    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    if (!db.isOpen())
        return false;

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

bool LocalStore::clearFileDownloaded(const QString &file_id)
{
    if (!m_open || file_id.isEmpty())
        return false;

    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    if (!db.isOpen())
        return false;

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

QList<LocalMessage> LocalStore::messages(int peer_type, qint64 peer_id, int limit) const
{
    QList<LocalMessage> result;
    if (!m_open)
        return result;

    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    QSqlQuery q(db);
    // 先按时间倒序取“最近 limit 条”，再翻回升序返回。
    // 不能直接 ORDER BY ts ASC LIMIT：那样超过 limit 后新发的消息反而会被截掉，
    // 切换会话重新加载时会看不到刚发出的消息。
    q.prepare("SELECT local_id, server_id, is_self, body, ts, request_id, state, sender_name, kind, sender_id, sender_avatar, file_id, file_downloaded, file_path "
              "FROM (SELECT local_id, server_id, is_self, body, ts, request_id, state, sender_name, kind, sender_id, sender_avatar, file_id, file_downloaded, file_path "
              "      FROM messages WHERE peer_type = ? AND peer_id = ? "
              "      ORDER BY ts DESC, local_id DESC LIMIT ?) "
              "ORDER BY ts ASC, local_id ASC;");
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
    return result;
}

QList<LocalMessage> LocalStore::messagesAround(int peer_type, qint64 peer_id,
                                               qint64 focus_local_id, int limit) const
{
    QList<LocalMessage> result;
    if (!m_open || focus_local_id <= 0 || limit <= 0)
        return result;

    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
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
        if (!q.exec() || !q.next())
            return result;
        focus_ts = q.value(0).toLongLong();
    }

    const QString columns =
        "local_id, server_id, is_self, body, ts, request_id, state, sender_name, kind, "
        "sender_id, sender_avatar, file_id, file_downloaded, file_path";
    const int before = limit / 2 + 1;   // 包含焦点消息本身
    const int after = qMax(0, limit - before);

    // 焦点以及之前的消息（取最近的 before 条，再翻回升序）
    {
        QSqlQuery q(db);
        q.prepare(QStringLiteral(
            "SELECT %1 FROM messages "
            "WHERE peer_type = ? AND peer_id = ? "
            "  AND (ts < ? OR (ts = ? AND local_id <= ?)) "
            "ORDER BY ts DESC, local_id DESC LIMIT ?;").arg(columns));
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
    }

    // 焦点之后的消息
    if (after > 0)
    {
        QSqlQuery q(db);
        q.prepare(QStringLiteral(
            "SELECT %1 FROM messages "
            "WHERE peer_type = ? AND peer_id = ? "
            "  AND (ts > ? OR (ts = ? AND local_id > ?)) "
            "ORDER BY ts ASC, local_id ASC LIMIT ?;").arg(columns));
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
    }

    return result;
}

QList<LocalSearchResult> LocalStore::searchMessages(const QString &keyword, int limit) const
{
    QList<LocalSearchResult> result;
    const QString key = keyword.trimmed();
    if (!m_open || key.isEmpty() || limit <= 0)
        return result;

    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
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
    QString file_id;
    if (kind == 2)
    {
        const QJsonDocument doc = QJsonDocument::fromJson(text.toUtf8());
        if (doc.isObject())
            file_id = doc.object().value(QStringLiteral("id")).toString();
    }
    // file_id 列是 NOT NULL，文本消息没有文件 id 时必须绑定空串而不是 NULL
    const QString fid = file_id.isNull() ? QStringLiteral("") : file_id;

    QSqlQuery q(db);
    q.prepare("INSERT INTO messages(peer_type, peer_id, server_id, is_self, body, ts, request_id, state, kind, file_id) "
              "VALUES (?, ?, NULL, 1, ?, ?, ?, ?, ?, ?);");
    q.addBindValue(peer_type);
    q.addBindValue(peer_id);
    q.addBindValue(text);
    q.addBindValue(ts);
    q.addBindValue(request_id);
    q.addBindValue(state);
    q.addBindValue(kind);
    q.addBindValue(fid);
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

bool LocalStore::upsertUserProfiles(const QList<Protocol::FriendInfo> &friends)
{
    if (!m_open)
        return false;

    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    if (!db.isOpen())
        return false;

    if (!db.transaction())
        return false;

    QSqlQuery q(db);
    q.prepare("INSERT INTO user_profiles(uid, account, nickname, avatar, signature, online, "
              "remark, muted, blocked, updated_at) "
              "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?) "
              "ON CONFLICT(uid) DO UPDATE SET "
              "account = excluded.account, nickname = excluded.nickname, "
              "avatar = excluded.avatar, signature = excluded.signature, "
              "online = excluded.online, remark = excluded.remark, "
              "muted = excluded.muted, blocked = excluded.blocked, "
              "updated_at = excluded.updated_at;");

    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    for (const Protocol::FriendInfo &f : friends)
    {
        q.addBindValue(f.id);
        q.addBindValue(f.account.isNull() ? QStringLiteral("") : f.account);
        q.addBindValue(f.nickname.isNull() ? QStringLiteral("") : f.nickname);
        q.addBindValue(f.avatar.isNull() ? QStringLiteral("") : f.avatar);
        q.addBindValue(f.signature.isNull() ? QStringLiteral("") : f.signature);
        q.addBindValue(f.online ? 1 : 0);
        q.addBindValue(f.remark.isNull() ? QStringLiteral("") : f.remark);
        q.addBindValue(f.muted ? 1 : 0);
        q.addBindValue(f.blocked ? 1 : 0);
        q.addBindValue(now);
        if (!q.exec())
        {
            qDebug() << "保存好友资料失败:" << q.lastError().text();
            db.rollback();
            return false;
        }
        q.finish();
    }

    return db.commit();
}

bool LocalStore::userProfile(qint64 uid, Protocol::FriendInfo &out) const
{
    if (!m_open || uid <= 0)
        return false;

    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    if (!db.isOpen())
        return false;

    QSqlQuery q(db);
    q.prepare("SELECT account, nickname, avatar, signature, online, remark, muted, blocked "
              "FROM user_profiles WHERE uid = ?;");
    q.addBindValue(uid);
    if (!q.exec() || !q.next())
        return false;

    out.id = uid;
    out.account = q.value(0).toString();
    out.nickname = q.value(1).toString();
    out.avatar = q.value(2).toString();
    out.signature = q.value(3).toString();
    out.online = q.value(4).toInt() != 0;
    out.remark = q.value(5).toString();
    out.muted = q.value(6).toInt() != 0;
    out.blocked = q.value(7).toInt() != 0;
    return true;
}

bool LocalStore::updateFriendSettings(qint64 uid, const QString &remark, bool muted, bool blocked)
{
    if (!m_open || uid <= 0)
        return false;

    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    if (!db.isOpen())
        return false;

    QSqlQuery q(db);
    q.prepare("UPDATE user_profiles SET remark = ?, muted = ?, blocked = ? WHERE uid = ?;");
    q.addBindValue(remark);
    q.addBindValue(muted ? 1 : 0);
    q.addBindValue(blocked ? 1 : 0);
    q.addBindValue(uid);
    return q.exec();
}

bool LocalStore::addSystemMessage(const QString &kind, qint64 from_id, const QString &title,
                                  const QString &body, qint64 ts)
{
    if (!m_open)
        return false;

    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    if (!db.isOpen())
        return false;

    QSqlQuery q(db);
    q.prepare("INSERT INTO system_messages(kind, from_id, title, body, ts, is_read) "
              "VALUES (?, ?, ?, ?, ?, 0);");
    q.addBindValue(kind);
    q.addBindValue(from_id);
    q.addBindValue(title);
    q.addBindValue(body);
    q.addBindValue(ts > 0 ? ts : QDateTime::currentMSecsSinceEpoch());
    return q.exec();
}

QList<LocalSystemMessage> LocalStore::systemMessages(int limit) const
{
    QList<LocalSystemMessage> out;
    if (!m_open)
        return out;

    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    if (!db.isOpen())
        return out;

    QSqlQuery q(db);
    q.prepare("SELECT id, kind, from_id, title, body, ts, is_read "
              "FROM system_messages ORDER BY ts DESC, id DESC LIMIT ?;");
    q.addBindValue(qMax(1, limit));
    if (!q.exec())
        return out;

    while (q.next())
    {
        LocalSystemMessage m;
        m.id = q.value(0).toLongLong();
        m.kind = q.value(1).toString();
        m.from_id = q.value(2).toLongLong();
        m.title = q.value(3).toString();
        m.body = q.value(4).toString();
        m.ts = q.value(5).toLongLong();
        m.read = q.value(6).toInt() != 0;
        out.append(m);
    }
    return out;
}

bool LocalStore::markSystemRead(qint64 id)
{
    if (!m_open || id <= 0)
        return false;
    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    QSqlQuery q(db);
    q.prepare("UPDATE system_messages SET is_read = 1 WHERE id = ?;");
    q.addBindValue(id);
    return q.exec();
}

bool LocalStore::markAllSystemRead()
{
    if (!m_open)
        return false;
    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    QSqlQuery q(db);
    return q.exec("UPDATE system_messages SET is_read = 1;");
}

int LocalStore::unreadSystemMessageCount() const
{
    if (!m_open)
        return 0;
    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    QSqlQuery q(db);
    q.prepare("SELECT COUNT(*) FROM system_messages WHERE is_read = 0;");
    return (q.exec() && q.next()) ? q.value(0).toInt() : 0;
}

bool LocalStore::upsertGroups(const QList<Protocol::GroupInfo> &groups)
{
    if (!m_open)
        return false;

    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    if (!db.isOpen())
        return false;

    if (!db.transaction())
        return false;

    QSqlQuery q(db);
    q.prepare("INSERT INTO group_info(group_id, name, avatar, owner_id, member_count, profile_version, updated_at) "
              "VALUES (?, ?, ?, ?, ?, ?, ?) "
              "ON CONFLICT(group_id) DO UPDATE SET "
              "name = excluded.name, avatar = excluded.avatar, owner_id = excluded.owner_id, "
              "member_count = excluded.member_count, profile_version = excluded.profile_version, "
              "updated_at = excluded.updated_at;");

    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    for (const Protocol::GroupInfo &g : groups)
    {
        q.addBindValue(g.group_id);
        q.addBindValue(g.name.isNull() ? QStringLiteral("") : g.name);
        q.addBindValue(g.avatar.isNull() ? QStringLiteral("") : g.avatar);
        q.addBindValue(g.owner_id);
        q.addBindValue(g.member_count);
        q.addBindValue(g.profile_version);
        q.addBindValue(now);
        if (!q.exec())
        {
            qDebug() << "保存群资料失败:" << q.lastError().text();
            db.rollback();
            return false;
        }
        q.finish();
    }

    return db.commit();
}

bool LocalStore::groupInfo(qint64 group_id, Protocol::GroupInfo &out) const
{
    if (!m_open || group_id <= 0)
        return false;

    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    if (!db.isOpen())
        return false;

    QSqlQuery q(db);
    q.prepare("SELECT name, owner_id, member_count, profile_version, avatar "
              "FROM group_info WHERE group_id = ?;");
    q.addBindValue(group_id);
    if (!q.exec() || !q.next())
        return false;

    out.group_id = group_id;
    out.name = q.value(0).toString();
    out.owner_id = q.value(1).toLongLong();
    out.member_count = q.value(2).toInt();
    out.profile_version = q.value(3).toInt();
    out.avatar = q.value(4).toString();
    return true;
}

QString LocalStore::groupRemark(qint64 group_id) const
{
    if (!m_open || group_id <= 0)
        return QString();
    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    if (!db.isOpen())
        return QString();
    QSqlQuery q(db);
    q.prepare("SELECT remark FROM group_info WHERE group_id = ?;");
    q.addBindValue(group_id);
    return (q.exec() && q.next()) ? q.value(0).toString() : QString();
}

bool LocalStore::setGroupRemark(qint64 group_id, const QString &remark)
{
    if (!m_open || group_id <= 0)
        return false;
    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    if (!db.isOpen())
        return false;
    QSqlQuery q(db);
    q.prepare("UPDATE group_info SET remark = ?, updated_at = ? WHERE group_id = ?;");
    q.addBindValue(remark);
    q.addBindValue(QDateTime::currentMSecsSinceEpoch());
    q.addBindValue(group_id);
    return q.exec();
}

bool LocalStore::updateGroupInfo(qint64 group_id, const QString &name, qint64 owner_id,
                                 int member_count, int profile_version, const QString &avatar)
{
    Protocol::GroupInfo info;
    info.group_id = group_id;
    info.name = name;
    info.avatar = avatar;
    info.owner_id = owner_id;
    info.member_count = member_count;
    info.profile_version = profile_version;
    return upsertGroups({info});
}

bool LocalStore::replaceGroupProfiles(qint64 group_id, int version,
                                      const QList<Protocol::GroupMemberInfo> &members)
{
    if (!m_open || group_id <= 0)
        return false;

    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    if (!db.isOpen())
        return false;

    {
        QSqlQuery current(db);
        current.prepare("SELECT version FROM group_profile_meta WHERE group_id = ?;");
        current.addBindValue(group_id);
        if (current.exec() && current.next() && current.value(0).toInt() > version)
            return true;   // 旧快照，忽略
    }

    if (!db.transaction())
        return false;

    // 先标记非活跃，再 UPSERT 本次快照成员；退群成员保留供历史消息使用
    QSqlQuery deactivate(db);
    deactivate.prepare("UPDATE group_member_profiles SET active = 0 WHERE group_id = ?;");
    deactivate.addBindValue(group_id);
    if (!deactivate.exec())
    {
        db.rollback();
        return false;
    }

    QSqlQuery upsert(db);
    upsert.prepare(
        "INSERT INTO group_member_profiles"
        "(group_id, user_id, account, nickname, avatar, signature, online, group_nickname, is_owner, active) "
        "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, 1) "
        "ON CONFLICT(group_id, user_id) DO UPDATE SET "
        "account = excluded.account, nickname = excluded.nickname, avatar = excluded.avatar, "
        "signature = excluded.signature, online = excluded.online, "
        "group_nickname = excluded.group_nickname, is_owner = excluded.is_owner, active = 1;");

    for (const Protocol::GroupMemberInfo &m : members)
    {
        upsert.addBindValue(group_id);
        upsert.addBindValue(m.user_id);
        upsert.addBindValue(m.account.isNull() ? QStringLiteral("") : m.account);
        upsert.addBindValue(m.nickname.isNull() ? QStringLiteral("") : m.nickname);
        upsert.addBindValue(m.avatar.isNull() ? QStringLiteral("") : m.avatar);
        upsert.addBindValue(m.signature.isNull() ? QStringLiteral("") : m.signature);
        upsert.addBindValue(m.online ? 1 : 0);
        upsert.addBindValue(m.group_nickname.isNull() ? QStringLiteral("") : m.group_nickname);
        upsert.addBindValue(m.is_owner ? 1 : 0);
        if (!upsert.exec())
        {
            qDebug() << "保存群成员资料失败:" << upsert.lastError().text();
            db.rollback();
            return false;
        }
        upsert.finish();
    }

    QSqlQuery meta(db);
    meta.prepare("INSERT INTO group_profile_meta(group_id, version) VALUES (?, ?) "
                 "ON CONFLICT(group_id) DO UPDATE SET version = excluded.version;");
    meta.addBindValue(group_id);
    meta.addBindValue(version);
    if (!meta.exec())
    {
        qDebug() << "保存群资料版本失败:" << meta.lastError().text();
        db.rollback();
        return false;
    }

    return db.commit();
}

bool LocalStore::groupMemberProfile(qint64 group_id, qint64 user_id,
                                    Protocol::GroupMemberInfo &out) const
{
    if (!m_open || group_id <= 0 || user_id <= 0)
        return false;

    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    if (!db.isOpen())
        return false;

    QSqlQuery q(db);
    q.prepare("SELECT account, nickname, avatar, signature, online, group_nickname, is_owner "
              "FROM group_member_profiles WHERE group_id = ? AND user_id = ?;");
    q.addBindValue(group_id);
    q.addBindValue(user_id);
    if (!q.exec() || !q.next())
        return false;

    out.user_id = user_id;
    out.account = q.value(0).toString();
    out.nickname = q.value(1).toString();
    out.avatar = q.value(2).toString();
    out.signature = q.value(3).toString();
    out.online = q.value(4).toInt() != 0;
    out.group_nickname = q.value(5).toString();
    out.is_owner = q.value(6).toInt() != 0;
    return true;
}

int LocalStore::groupProfileVersion(qint64 group_id) const
{
    if (!m_open || group_id <= 0)
        return 0;

    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    if (!db.isOpen())
        return 0;

    QSqlQuery q(db);
    q.prepare("SELECT version FROM group_profile_meta WHERE group_id = ?;");
    q.addBindValue(group_id);
    if (q.exec() && q.next())
        return q.value(0).toInt();
    return 0;
}

bool LocalStore::setState(int peer_type, qint64 server_id, int state)
{
    if (!m_open || server_id <= 0)
        return false;

    QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    QSqlQuery q(db);
    q.prepare("UPDATE messages SET state = ? "
              "WHERE peer_type = ? AND server_id = ? AND state < ?;");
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
