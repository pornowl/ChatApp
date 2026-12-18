#include "serverdatabase.h"
#include "database/schemamigration.h"
#include "logger.h"
#include "messagestore.h"
#include "tokens.h"

#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QSqlRecord>
#include <QUuid>

// 仅检查无法增量升级的早期结构。可兼容的新增字段在初始化时迁移。
static bool schemaIsOutdated(const QString &path)
{
    if (!QFileInfo::exists(path))
        return false;

    bool outdated = false;
    const QString conn = QStringLiteral("schema_probe");

    {
        QSqlDatabase probe = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), conn);
        probe.setDatabaseName(path);

        if (probe.open())
        {
            QSqlQuery q(probe);

            // 表里有这一列吗；tableExists 顺带告诉我们表本身在不在
            auto hasColumn = [&q](const QString &table, const QString &column, bool &tableExists) {
                tableExists = false;
                if (!q.exec(QStringLiteral("PRAGMA table_info(%1);").arg(table)))
                    return false;

                bool found = false;
                while (q.next())
                {
                    tableExists = true;
                    if (q.value(1).toString() == column)
                        found = true;
                }
                return found;
            };

            bool exists = false;
            // users 存在但没有 avatar：老库
            if (!hasColumn(QStringLiteral("users"), QStringLiteral("avatar"), exists) && exists)
                outdated = true;

            // group_members 存在但没有 last_msg_id：中间版本建的库
            if (!outdated
                && !hasColumn(QStringLiteral("group_members"), QStringLiteral("last_msg_id"), exists)
                && exists)
                outdated = true;
        }

        probe.close();
    }

    QSqlDatabase::removeDatabase(conn);
    return outdated;
}

bool ServerDatabase::open(const QString &data_dir)
{
    const QString db_path = data_dir + QStringLiteral("/chatserver.db");

    // 老版本把库放在 exe 旁边：搬到 AppData 一次
    {
        const QString legacy = QCoreApplication::applicationDirPath()
                               + QStringLiteral("/chatserver.db");

        if (!QFile::exists(db_path) && QFile::exists(legacy))
        {
            if (QFile::rename(legacy, db_path))
                LOG_INFO() << "数据库已迁移到" << db_path;
            else if (QFile::copy(legacy, db_path))
                QFile::remove(legacy);

            // WAL / SHM 跟着主库一起搬，避免留下旧日志
            for (const QString &suffix : {QStringLiteral("-wal"), QStringLiteral("-shm")})
            {
                if (QFile::exists(legacy + suffix))
                {
                    QFile::remove(db_path + suffix);
                    QFile::rename(legacy + suffix, db_path + suffix);
                }
            }
        }
    }

    LOG_INFO() << "数据库:" << db_path;

    // 仅对不兼容的早期数据库走备份重建流程。
    if (schemaIsOutdated(db_path))
    {
        // 探测连接关闭后仍有写入日志时，单独搬走主库可能丢失已提交的数据。
        if (QFileInfo(db_path + "-wal").size() > 0 || QFile::exists(db_path + "-shm"))
        {
            LOG_CRITICAL() << "旧库仍有 WAL 文件，取消重建" << db_path;
            return false;
        }
        QString backup = db_path + QStringLiteral(".bak");
        if (QFile::exists(backup))
            backup += "." + QUuid::createUuid().toString(QUuid::WithoutBraces);
        if (!QFile::rename(db_path, backup))
        {
            LOG_CRITICAL() << "旧库备份失败，取消重建" << db_path;
            return false;
        }
        LOG_WARNING() << "数据库结构过旧，已备份为" << backup << "，按新表结构重建";
    }

    // SQLite初始化
    QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE");
    db.setDatabaseName(db_path);
    if (!db.open())
    {
        LOG_CRITICAL() << db.lastError();
        return false;
    }

    return initializeSchema();
}

static bool configureConnection(const QSqlDatabase &db)
{
    // 开启外键约束
    QSqlQuery q(db);
    if (!q.exec("PRAGMA foreign_keys = ON"))
    {
        LOG_CRITICAL() << "开启外键约束失败：" << q.lastError();
        return false;
    }

    // WAL：读不阻塞写，写不阻塞读；NORMAL 比 FULL 少一次 fsync
    q.exec("PRAGMA journal_mode = WAL;");
    q.exec("PRAGMA synchronous = NORMAL;");
    q.exec("PRAGMA busy_timeout = 5000;");
    q.exec("PRAGMA temp_store = MEMORY;");
    q.exec("PRAGMA cache_size = -20000;");
    return true;
}

static bool createUsers(const QSqlDatabase &db)
{
    QSqlQuery q(db);
    // 用户表定义
    QString sql = "CREATE TABLE IF NOT EXISTS users(user_id INTEGER PRIMARY KEY,"
                  "account TEXT NOT NULL UNIQUE,"
                  "password TEXT NOT NULL,"
                  "nickname TEXT,"
                  "avatar TEXT NOT NULL DEFAULT '',"
                  "signature TEXT NOT NULL DEFAULT '',"
                  "online INTEGER DEFAULT 0)";

    if (!q.exec(sql))
    {
        LOG_CRITICAL() << db.lastError().text();
        return false;
    }

    // 兼容已有库：补签名列
    {
        QSqlQuery info(db);
        bool has_signature = false;
        if (info.exec(QStringLiteral("PRAGMA table_info(users);")))
        {
            while (info.next())
                if (info.value(1).toString() == QStringLiteral("signature"))
                    has_signature = true;
        }
        if (!has_signature
            && !q.exec(QStringLiteral(
                "ALTER TABLE users ADD COLUMN signature TEXT NOT NULL DEFAULT '';")))
        {
            LOG_CRITICAL() << "补充 users.signature 失败:" << q.lastError().text();
            return false;
        }
    }

    // 密码盐：users.password 存的是 PBKDF2 结果，盐单独一张表；
    // 不支持旧的明文账号，历史数据直接重新注册。
    sql = "CREATE TABLE IF NOT EXISTS user_password_salts("
          "user_id INTEGER PRIMARY KEY,"
          "salt TEXT NOT NULL,"
          "iterations INTEGER NOT NULL,"
          "FOREIGN KEY (user_id) REFERENCES users(user_id));";

    if (!q.exec(sql))
    {
        LOG_CRITICAL() << "创建 user_password_salts 表失败:" << q.lastError().text();
        return false;
    }
    return true;
}

static bool createFriends(const QSqlDatabase &db)
{
    QSqlQuery q(db);
    // 好友表定义
    QString sql = "CREATE TABLE IF NOT EXISTS friends(user_id INTEGER NOT NULL,"
          "friend_id INTEGER NOT NULL,"
          "remark TEXT NOT NULL DEFAULT '',"
          "muted INTEGER NOT NULL DEFAULT 0,"
          "blocked INTEGER NOT NULL DEFAULT 0,"
          "FOREIGN KEY (user_id) REFERENCES users(user_id),"
          "FOREIGN KEY (friend_id) REFERENCES users(user_id),"
          "PRIMARY KEY(user_id, friend_id));";

    if (!q.exec(sql))
    {
        LOG_DEBUG() << db.lastError().text();
        return false;
    }

    // 兼容已有好友表：补备注/免打扰/黑名单
    {
        QSqlQuery info(db);
        QSet<QString> cols;
        if (info.exec(QStringLiteral("PRAGMA table_info(friends);")))
            while (info.next())
                cols.insert(info.value(1).toString());

        const QList<QPair<QString, QString>> additions = {
            {QStringLiteral("remark"), QStringLiteral("ALTER TABLE friends ADD COLUMN remark TEXT NOT NULL DEFAULT '';")},
            {QStringLiteral("muted"), QStringLiteral("ALTER TABLE friends ADD COLUMN muted INTEGER NOT NULL DEFAULT 0;")},
            {QStringLiteral("blocked"), QStringLiteral("ALTER TABLE friends ADD COLUMN blocked INTEGER NOT NULL DEFAULT 0;")}
        };
        for (const auto &a : additions)
        {
            if (!cols.contains(a.first) && !q.exec(a.second))
            {
                LOG_CRITICAL() << "补充 friends." << a.first << "失败:" << q.lastError().text();
                return false;
            }
        }
    }
    return true;
}

static bool createFriendRequests(const QSqlDatabase &db)
{
    QSqlQuery q(db);
    // 好友申请表
    QString sql = "CREATE TABLE IF NOT EXISTS friend_requests("
          "req_id INTEGER PRIMARY KEY AUTOINCREMENT,"
          "from_id INTEGER NOT NULL,"
          "to_id INTEGER NOT NULL,"
          "created_at INTEGER NOT NULL,"
          "status INTEGER NOT NULL DEFAULT 0,"        // 0=待处理 1=同意 2=拒绝
          "message TEXT NOT NULL DEFAULT '',"
          "FOREIGN KEY (from_id) REFERENCES users(user_id),"
          "FOREIGN KEY (to_id) REFERENCES users(user_id));";

    if (!q.exec(sql))
    {
        LOG_CRITICAL() << "创建 friend_requests 表失败:" << q.lastError().text();
        return false;
    }

    if (!q.exec("CREATE INDEX IF NOT EXISTS idx_freq_to ON friend_requests(to_id, status);"))
    {
        LOG_CRITICAL() << "创建 idx_freq_to 失败:" << q.lastError().text();
        return false;
    }
    return true;
}

static bool createGroups(const QSqlDatabase &db)
{
    QSqlQuery q(db);
    // 群聊：群 / 成员 / 入群申请 / 群消息历史
    QString sql = "CREATE TABLE IF NOT EXISTS groups("
          "group_id INTEGER PRIMARY KEY,"
          "name TEXT NOT NULL,"
          "avatar TEXT NOT NULL DEFAULT '',"
          "owner_id INTEGER NOT NULL,"
          "created_at INTEGER NOT NULL,"
          "profile_version INTEGER NOT NULL DEFAULT 1,"
          "FOREIGN KEY (owner_id) REFERENCES users(user_id));";
    if (!q.exec(sql)) { LOG_CRITICAL() << "创建 groups 表失败:" << q.lastError().text(); return false; }

    // 兼容没有 profile_version 的旧库；测试流程会直接删库，这里只是兜底
    {
        QSqlQuery info(db);
        bool has_profile_version = false;
        if (info.exec(QStringLiteral("PRAGMA table_info(groups);")))
        {
            while (info.next())
            {
                if (info.value(1).toString() == QStringLiteral("profile_version"))
                    has_profile_version = true;
            }
        }
        if (!has_profile_version
            && !q.exec(QStringLiteral(
                "ALTER TABLE groups ADD COLUMN profile_version INTEGER NOT NULL DEFAULT 1;")))
        {
            LOG_CRITICAL() << "补充 groups.profile_version 失败:" << q.lastError().text();
            return false;
        }
    }

    // 兼容没有群头像字段的旧库
    {
        QSqlQuery info(db);
        bool has_avatar = false;
        if (info.exec(QStringLiteral("PRAGMA table_info(groups);")))
        {
            while (info.next())
                if (info.value(1).toString() == QStringLiteral("avatar"))
                    has_avatar = true;
        }
        if (!has_avatar
            && !q.exec(QStringLiteral(
                "ALTER TABLE groups ADD COLUMN avatar TEXT NOT NULL DEFAULT '';")))
        {
            LOG_CRITICAL() << "补充 groups.avatar 失败:" << q.lastError().text();
            return false;
        }
    }

    sql = "CREATE TABLE IF NOT EXISTS group_members("
          "group_id INTEGER NOT NULL,"
          "user_id INTEGER NOT NULL,"
          "joined_at INTEGER NOT NULL,"
          "last_msg_id INTEGER NOT NULL DEFAULT 0,"   // 该成员在群里已收到的最大 msg_id（离线补发游标）
          "PRIMARY KEY(group_id, user_id),"
          "FOREIGN KEY (group_id) REFERENCES groups(group_id),"
          "FOREIGN KEY (user_id) REFERENCES users(user_id));";
    if (!q.exec(sql)) { LOG_CRITICAL() << "创建 group_members 表失败:" << q.lastError().text(); return false; }

    // 群内昵称：每个群各存一份；没有记录时回退到 users.nickname。
    // 单独建表而不是给 group_members 加列，老库不用备份重建。
    sql = "CREATE TABLE IF NOT EXISTS group_member_nicknames("
          "group_id INTEGER NOT NULL,"
          "user_id INTEGER NOT NULL,"
          "nickname TEXT NOT NULL,"
          "updated_at INTEGER NOT NULL,"
          "PRIMARY KEY(group_id, user_id),"
          "FOREIGN KEY (group_id) REFERENCES groups(group_id),"
          "FOREIGN KEY (user_id) REFERENCES users(user_id));";
    if (!q.exec(sql)) { LOG_CRITICAL() << "创建 group_member_nicknames 表失败:" << q.lastError().text(); return false; }

    sql = "CREATE TABLE IF NOT EXISTS group_requests("
          "req_id INTEGER PRIMARY KEY AUTOINCREMENT,"
          "group_id INTEGER NOT NULL,"
          "from_id INTEGER NOT NULL,"
          "message TEXT NOT NULL DEFAULT '',"
          "created_at INTEGER NOT NULL,"
          "status INTEGER NOT NULL DEFAULT 0,"
          "FOREIGN KEY (group_id) REFERENCES groups(group_id),"
          "FOREIGN KEY (from_id) REFERENCES users(user_id));";
    if (!q.exec(sql)) { LOG_CRITICAL() << "创建 group_requests 表失败:" << q.lastError().text(); return false; }

    if (!q.exec("CREATE UNIQUE INDEX IF NOT EXISTS idx_greq_pending "
                "ON group_requests(group_id, from_id) WHERE status = 0;"))
    {
        LOG_CRITICAL() << "创建 idx_greq_pending 失败:" << q.lastError().text();
        return false;
    }

    sql = "CREATE TABLE IF NOT EXISTS group_messages("
          "msg_id INTEGER PRIMARY KEY AUTOINCREMENT,"
          "group_id INTEGER NOT NULL,"
          "from_id INTEGER NOT NULL,"
          "body TEXT NOT NULL,"
          "kind INTEGER NOT NULL DEFAULT 0,"          // 0=文本 1=图片（body 是 base64）
          "created_at INTEGER NOT NULL,"
          "request_id TEXT,"
          "file_name TEXT,"
          "file_size INTEGER NOT NULL DEFAULT 0,"
          "FOREIGN KEY (group_id) REFERENCES groups(group_id),"
          "FOREIGN KEY (from_id) REFERENCES users(user_id));";
    if (!q.exec(sql)) { LOG_CRITICAL() << "创建 group_messages 表失败:" << q.lastError().text(); return false; }

    // 只记录游标之后已确认的乱序消息。退群或解散时自动清理。
    if (!q.exec("CREATE TABLE IF NOT EXISTS group_delivery_acks("
                "group_id INTEGER NOT NULL,user_id INTEGER NOT NULL,msg_id INTEGER NOT NULL,"
                "PRIMARY KEY(group_id,user_id,msg_id),"
                "FOREIGN KEY(group_id,user_id) REFERENCES group_members(group_id,user_id) ON DELETE CASCADE,"
                "FOREIGN KEY(msg_id) REFERENCES group_messages(msg_id) ON DELETE CASCADE)"))
        return false;
    if (!q.exec("CREATE TABLE IF NOT EXISTS pending_receipts("
                "msg_id INTEGER PRIMARY KEY REFERENCES messages(msg_id) ON DELETE CASCADE,"
                "sender_id INTEGER NOT NULL,state INTEGER NOT NULL)"))
        return false;
    if (!q.exec("CREATE INDEX IF NOT EXISTS idx_receipt_sender ON pending_receipts(sender_id,msg_id)"))
        return false;

    // 离线补发的查询就是 (group_id, msg_id > ?)，这个索引决定它快不快
    if (!q.exec("CREATE INDEX IF NOT EXISTS idx_gmsg_group ON group_messages(group_id, msg_id);"))
    {
        LOG_CRITICAL() << "创建 idx_gmsg_group 失败:" << q.lastError().text();
        return false;
    }
    return true;
}

static bool createFiles(const QSqlDatabase &db)
{
    QSqlQuery q(db);
    // 文件服务：只存元数据，内容在磁盘上
    QString sql = "CREATE TABLE IF NOT EXISTS files("
          "file_id TEXT PRIMARY KEY,"
          "owner_id INTEGER NOT NULL,"
          "name TEXT NOT NULL,"
          "size INTEGER NOT NULL,"
          "sha256 TEXT,"
          "created_at INTEGER NOT NULL,"
          "FOREIGN KEY (owner_id) REFERENCES users(user_id));";
    if (!q.exec(sql)) { LOG_CRITICAL() << "创建 files 表失败:" << q.lastError().text(); return false; }
    // 旧文件没有上传时的校验值，不能用当前磁盘内容冒充原始摘要。
    if (!db.record("files").contains("sha256") && !q.exec("ALTER TABLE files ADD COLUMN sha256 TEXT"))
    {
        LOG_CRITICAL() << "增加文件校验字段失败:" << q.lastError().text();
        return false;
    }
    return true;
}

static bool createIndexes(const QSqlDatabase &db)
{
    QSqlQuery q(db);
    // 补上热点查询的索引（老库没有这些列也没关系，都是独立索引）
    const char *index_sql[] = {
        "CREATE INDEX IF NOT EXISTS idx_gm_user ON group_members(user_id);",
        "CREATE INDEX IF NOT EXISTS idx_groups_owner ON groups(owner_id);",
        "CREATE INDEX IF NOT EXISTS idx_freq_from ON friend_requests(from_id, to_id, status);",
        "CREATE INDEX IF NOT EXISTS idx_greq_group_status ON group_requests(group_id, status);"
    };

    for (const char *sql_text : index_sql)
    {
        if (!q.exec(QString::fromLatin1(sql_text)))
        {
            LOG_CRITICAL() << "创建索引失败:" << sql_text << q.lastError().text();
            return false;
        }
    }
    return true;
}

bool ServerDatabase::initializeSchema()
{
    const auto db = QSqlDatabase::database(QSqlDatabase::defaultConnection, false);
    if (!db.isOpen() || !configureConnection(db)
        || !createUsers(db)
        || !createFriends(db))
        return false;

    // 消息表（落库 + 离线补发）
    if (!MessageStore::init())
    {
        LOG_CRITICAL() << "初始化消息表失败，服务端停止启动";
        return false;
    }

    if (!createFriendRequests(db)
        || !createGroups(db)
        || !SchemaMigration::ensureMessageRequests()
        || !createFiles(db)
        || !createIndexes(db))
        return false;

    QString token_err;
    if (!TokenStore::ensureSchema(token_err))
    {
        LOG_CRITICAL() << "创建 auth_tokens 表失败:" << token_err;
        return false;
    }
    TokenStore::cleanupExpired();
    return true;
}
