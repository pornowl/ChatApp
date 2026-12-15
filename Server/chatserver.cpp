// 会话与基础设施：库表初始化、连接准入/空闲回收、消息分发、发送背压。
#include "chatserver.h"
#include "messagestore.h"
#include "fileioworker.h"
#include "logger.h"
#include "servermetrics.h"
#include "tokens.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QSslCertificate>
#include <QSslError>
#include <QSslKey>
#include <QSslSocket>
#include <QThread>
#include <QTimer>

// 本项目不做 ALTER 迁移：表结构一变，就把旧库改名备份，然后按新定义重建。
// 返回 true 表示旧库的结构和当前代码对不上。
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

ChatServer::ChatServer(QObject *parent): QSslServer(parent)
{
    initServer();   // 构造时初始化

    setupFileWorker();
    loadLimits();

    m_auth_pool.setMaxThreadCount(qMax(2, QThread::idealThreadCount() / 2));

    // QSslServer 在握手完成后把 socket 放进 pending 队列，并发 pendingConnectionAvailable；
    // 这里不能等 newConnection，否则 TLS 连接永远不会被接走。
    connect(this, &QTcpServer::pendingConnectionAvailable, this,
            [this]() { handleNewClient(); });

    // 每 30 秒清扫：空闲连接、过期限流桶；空闲超时较短时相应缩短
    const int sweep_ms = (m_idle_timeout_sec > 0)
                             ? qBound(1000, m_idle_timeout_sec * 1000 / 4, 30000)
                             : 30000;
    m_housekeeping_timer.setInterval(sweep_ms);
    connect(&m_housekeeping_timer, &QTimer::timeout, this, &ChatServer::housekeeping);
    m_housekeeping_timer.start();
}

ChatServer::~ChatServer()
{
    m_auth_pool.clear();
    m_auth_pool.waitForDone();

    if (m_file_thread)
    {
        m_file_thread->quit();
        if (!m_file_thread->wait(5000))
        {
            m_file_thread->terminate();
            m_file_thread->wait();
        }
    }

    // worker 由 QThread::finished -> deleteLater 负责释放
    m_file_worker = nullptr;

    delete m_file_thread;
    m_file_thread = nullptr;
}

void ChatServer::setupFileWorker()
{
    m_file_thread = new QThread;
    m_file_worker = new FileIoWorker;
    m_file_worker->moveToThread(m_file_thread);

    connect(m_file_thread, &QThread::finished,
            m_file_worker, &QObject::deleteLater);

    connect(this, &ChatServer::requestWriteUploadChunk,
            m_file_worker, &FileIoWorker::writeUploadChunk, Qt::QueuedConnection);
    connect(this, &ChatServer::requestAbortUpload,
            m_file_worker, &FileIoWorker::abortUpload, Qt::QueuedConnection);
    connect(this, &ChatServer::requestReadDownloadChunk,
            m_file_worker, &FileIoWorker::readDownloadChunk, Qt::QueuedConnection);

    connect(m_file_worker, &FileIoWorker::uploadFinished,
            this, &ChatServer::onUploadFinished, Qt::QueuedConnection);
    connect(m_file_worker, &FileIoWorker::downloadChunkReady,
            this, &ChatServer::onDownloadChunkReady, Qt::QueuedConnection);
    connect(m_file_worker, &FileIoWorker::downloadFailed,
            this, &ChatServer::onDownloadFailed, Qt::QueuedConnection);

    m_file_thread->start();
}

void ChatServer::loadLimits()
{
    auto env_int = [](const char *name, int fallback, int min_value, int max_value)
    {
        bool ok = false;
        const int value = qEnvironmentVariableIntValue(name, &ok);
        return ok ? qBound(min_value, value, max_value) : fallback;
    };

    m_auth_queue_max = env_int("MYCHAT_AUTH_QUEUE_MAX", 64, 1, 10000);
    m_auth_account_limit = env_int("MYCHAT_AUTH_ACCOUNT_LIMIT", 5, 1, 1000);
    m_auth_ip_limit = env_int("MYCHAT_AUTH_IP_LIMIT", 60, 1, 100000);
    m_auth_window_sec = env_int("MYCHAT_AUTH_WINDOW_SEC", 60, 1, 3600);

    m_max_connections = env_int("MYCHAT_MAX_CONNECTIONS", 1000, 1, 100000);
    m_max_connections_per_ip = env_int("MYCHAT_MAX_CONNECTIONS_PER_IP", 50, 1, 10000);
    m_idle_timeout_sec = env_int("MYCHAT_IDLE_TIMEOUT_SEC", 600, 0, 86400);

    bool ok = false;
    const qint64 write_buffer = qEnvironmentVariable("MYCHAT_MAX_WRITE_BUFFER").toLongLong(&ok);
    m_max_write_buffer = ok ? qBound<qint64>(64 * 1024, write_buffer, 256LL * 1024 * 1024)
                            : 4LL * 1024 * 1024;

    LOG_INFO() << "limits: auth_queue=" << m_auth_queue_max
               << "account_limit=" << m_auth_account_limit
               << "ip_limit=" << m_auth_ip_limit
               << "window=" << m_auth_window_sec << "s"
               << "max_conns=" << m_max_connections
               << "per_ip=" << m_max_connections_per_ip
               << "idle=" << m_idle_timeout_sec << "s"
               << "write_buffer=" << m_max_write_buffer;
}

bool ChatServer::setupTls()
{
    if (!QSslSocket::supportsSsl())
    {
        LOG_CRITICAL() << "Qt 没有可用的 TLS 后端，请检查 OpenSSL DLL";
        return false;
    }

    m_tls_cert_path = qEnvironmentVariable("MYCHAT_TLS_CERT").trimmed();
    if (m_tls_cert_path.isEmpty())
        m_tls_cert_path = m_data_dir + QStringLiteral("/certs/server.crt");

    m_tls_key_path = qEnvironmentVariable("MYCHAT_TLS_KEY").trimmed();
    if (m_tls_key_path.isEmpty())
        m_tls_key_path = m_data_dir + QStringLiteral("/certs/server.key");

    QFile cert_file(m_tls_cert_path);
    QFile key_file(m_tls_key_path);
    if (!cert_file.open(QIODevice::ReadOnly) || !key_file.open(QIODevice::ReadOnly))
    {
        LOG_CRITICAL() << "TLS 证书/私钥文件无法读取"
                       << " cert =" << m_tls_cert_path
                       << " key =" << m_tls_key_path
                       << "；请先运行 python tools/gen_dev_cert.py";
        return false;
    }

    const QSslCertificate cert(cert_file.readAll(), QSsl::Pem);
    const QSslKey key(key_file.readAll(), QSsl::Rsa, QSsl::Pem, QSsl::PrivateKey);

    if (cert.isNull() || key.isNull())
    {
        LOG_CRITICAL() << "TLS 证书/私钥加载失败"
                       << " cert =" << m_tls_cert_path
                       << " key =" << m_tls_key_path
                       << "；请先运行 python tools/gen_dev_cert.py";
        return false;
    }

    m_ssl_config = QSslConfiguration::defaultConfiguration();
    m_ssl_config.setLocalCertificate(cert);
    m_ssl_config.setPrivateKey(key);
    m_ssl_config.setPeerVerifyMode(QSslSocket::VerifyNone); // 客户端身份由 token/密码认证
    m_ssl_config.setProtocol(QSsl::TlsV1_2OrLater);

    setSslConfiguration(m_ssl_config);
    setHandshakeTimeout(10000);

    connect(this, &QSslServer::sslErrors, this,
            [](QSslSocket *, const QList<QSslError> &errors)
            {
                for (const QSslError &error : errors)
                    LOG_WARNING() << "TLS 握手错误:" << error.errorString();
            });

    connect(this, &QSslServer::errorOccurred, this,
            [](QSslSocket *socket, QAbstractSocket::SocketError error)
            {
                LOG_DEBUG() << "TLS socket 错误:" << error << socket->errorString();
            });

    m_tls_ready = true;
    LOG_INFO() << "TLS 已启用，证书:" << m_tls_cert_path
               << "，协议库:" << QSslSocket::sslLibraryVersionString();
    return true;
}

void ChatServer::initServer()
{
    // 数据库放 %APPDATA%\MyChat\ChatServer：安装目录只读也能跑
    // 设了 MYCHAT_DATA_DIR 就用它（便携模式 / 测试用）
    QString data_dir = qEnvironmentVariable("MYCHAT_DATA_DIR");
    if (data_dir.isEmpty())
        data_dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    if (data_dir.isEmpty())
        data_dir = QCoreApplication::applicationDirPath();
    QDir().mkpath(data_dir);

    const QString db_path = data_dir + QStringLiteral("/chatserver.db");
    m_db_path = db_path;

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

    m_data_dir = data_dir;
    LOG_INFO() << "数据库:" << db_path << " 文件目录:" << filesDir();

    // 旧库结构对不上就先备份再重建（不做 ALTER TABLE）
    if (schemaIsOutdated(db_path))
    {
        const QString backup = db_path + QStringLiteral(".bak");
        QFile::remove(backup);
        QFile::remove(db_path + QStringLiteral("-wal"));
        QFile::remove(db_path + QStringLiteral("-shm"));
        if (QFile::rename(db_path, backup))
            LOG_WARNING() << "数据库结构过旧，已备份为" << backup << "，按新表结构重建";
        else
            LOG_WARNING() << "数据库结构过旧且备份失败:" << db_path;
    }

    // SQLite初始化
    QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE");
    db.setDatabaseName(db_path);
    if (!db.open())
    {
        LOG_CRITICAL() << db.lastError();
        return;
    }

    // 开启外键约束
    QSqlQuery q(db);
    if (!q.exec("PRAGMA foreign_keys = ON"))
    {
        LOG_CRITICAL() << "开启外键约束失败：" << q.lastError();
        return;
    }

    // WAL：读不阻塞写，写不阻塞读；NORMAL 比 FULL 少一次 fsync
    q.exec("PRAGMA journal_mode = WAL;");
    q.exec("PRAGMA synchronous = NORMAL;");
    q.exec("PRAGMA busy_timeout = 5000;");
    q.exec("PRAGMA temp_store = MEMORY;");
    q.exec("PRAGMA cache_size = -20000;");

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
        return;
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
            return;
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
        return;
    }

    // 好友表定义
    sql = "CREATE TABLE IF NOT EXISTS friends(user_id INTEGER NOT NULL,"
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
        return;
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
                return;
            }
        }
    }

    // 消息表（落库 + 离线补发）
    if (!MessageStore::init())
    {
        LOG_CRITICAL() << "初始化消息表失败，服务端停止启动";
        return;
    }

    // 好友申请表
    sql = "CREATE TABLE IF NOT EXISTS friend_requests("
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
        return;
    }

    if (!q.exec("CREATE INDEX IF NOT EXISTS idx_freq_to ON friend_requests(to_id, status);"))
    {
        LOG_CRITICAL() << "创建 idx_freq_to 失败:" << q.lastError().text();
        return;
    }

    // 群聊：群 / 成员 / 入群申请 / 群消息历史
    sql = "CREATE TABLE IF NOT EXISTS groups("
          "group_id INTEGER PRIMARY KEY,"
          "name TEXT NOT NULL,"
          "avatar TEXT NOT NULL DEFAULT '',"
          "owner_id INTEGER NOT NULL,"
          "created_at INTEGER NOT NULL,"
          "profile_version INTEGER NOT NULL DEFAULT 1,"
          "FOREIGN KEY (owner_id) REFERENCES users(user_id));";
    if (!q.exec(sql)) { LOG_CRITICAL() << "创建 groups 表失败:" << q.lastError().text(); return; }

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
            return;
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
            return;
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
    if (!q.exec(sql)) { LOG_CRITICAL() << "创建 group_members 表失败:" << q.lastError().text(); return; }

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
    if (!q.exec(sql)) { LOG_CRITICAL() << "创建 group_member_nicknames 表失败:" << q.lastError().text(); return; }

    sql = "CREATE TABLE IF NOT EXISTS group_requests("
          "req_id INTEGER PRIMARY KEY AUTOINCREMENT,"
          "group_id INTEGER NOT NULL,"
          "from_id INTEGER NOT NULL,"
          "message TEXT NOT NULL DEFAULT '',"
          "created_at INTEGER NOT NULL,"
          "status INTEGER NOT NULL DEFAULT 0,"
          "FOREIGN KEY (group_id) REFERENCES groups(group_id),"
          "FOREIGN KEY (from_id) REFERENCES users(user_id));";
    if (!q.exec(sql)) { LOG_CRITICAL() << "创建 group_requests 表失败:" << q.lastError().text(); return; }

    if (!q.exec("CREATE UNIQUE INDEX IF NOT EXISTS idx_greq_pending "
                "ON group_requests(group_id, from_id) WHERE status = 0;"))
    {
        LOG_CRITICAL() << "创建 idx_greq_pending 失败:" << q.lastError().text();
        return;
    }

    sql = "CREATE TABLE IF NOT EXISTS group_messages("
          "msg_id INTEGER PRIMARY KEY AUTOINCREMENT,"
          "group_id INTEGER NOT NULL,"
          "from_id INTEGER NOT NULL,"
          "body TEXT NOT NULL,"
          "kind INTEGER NOT NULL DEFAULT 0,"          // 0=文本 1=图片（body 是 base64）
          "created_at INTEGER NOT NULL,"
          "FOREIGN KEY (group_id) REFERENCES groups(group_id),"
          "FOREIGN KEY (from_id) REFERENCES users(user_id));";
    if (!q.exec(sql)) { LOG_CRITICAL() << "创建 group_messages 表失败:" << q.lastError().text(); return; }

    // 离线补发的查询就是 (group_id, msg_id > ?)，这个索引决定它快不快
    if (!q.exec("CREATE INDEX IF NOT EXISTS idx_gmsg_group ON group_messages(group_id, msg_id);"))
    {
        LOG_CRITICAL() << "创建 idx_gmsg_group 失败:" << q.lastError().text();
        return;
    }

    // 文件服务：只存元数据，内容在磁盘上
    sql = "CREATE TABLE IF NOT EXISTS files("
          "file_id TEXT PRIMARY KEY,"
          "owner_id INTEGER NOT NULL,"
          "name TEXT NOT NULL,"
          "size INTEGER NOT NULL,"
          "created_at INTEGER NOT NULL,"
          "FOREIGN KEY (owner_id) REFERENCES users(user_id));";
    if (!q.exec(sql)) { LOG_CRITICAL() << "创建 files 表失败:" << q.lastError().text(); return; }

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
            return;
        }
    }

    QString token_err;
    if (!TokenStore::ensureSchema(token_err))
    {
        LOG_CRITICAL() << "创建 auth_tokens 表失败:" << token_err;
        return;
    }
    TokenStore::cleanupExpired();

    if (!setupTls())
        return;

    // 启动监听
    this->listen(QHostAddress::AnyIPv4, PORT);
    if (!isListening())
        LOG_CRITICAL() << "服务器监听失败:" << errorString();
    LOG_INFO() << "服务器开始监听......";
}


void ChatServer::closeConnection(QTcpSocket *sc)
{
    if (sc == nullptr)
        return;

    // QSslServer 的 socket 是 server 的子对象；必须显式 deleteLater，
    // 否则长时间运行会积累已断开的 QSslSocket。
    if (sc->property("mychat_closing").toBool())
        return;
    sc->setProperty("mychat_closing", true);

    cleanupFileSessionsForSocket(sc);

    auto it = m_clients.find(sc);
    if (it != m_clients.end())
    {
        const qint64 user_id = it.value().m_user_id;
        const QString ip = sc->peerAddress().toString();

        // 只有映射还指向这条连接时才删（重复登录时已经指向新连接）
        bool went_offline = false;
        if (user_id > 0 && m_socket_by_user.value(user_id) == sc)
        {
            m_socket_by_user.remove(user_id);
            went_offline = true;
        }

        m_clients.erase(it);

        if (went_offline)
            broadcastPresence(user_id, false);

        auto ip_it = m_connections_by_ip.find(ip);
        if (ip_it != m_connections_by_ip.end())
        {
            if (--ip_it.value() <= 0)
                m_connections_by_ip.erase(ip_it);
        }

        ServerMetrics::instance().setActiveConnections(m_clients.size());
    }

    sc->disconnectFromHost();
    sc->deleteLater();
}

void ChatServer::handleNewClient()
{
    QTcpSocket *sc = nextPendingConnection();
    if (sc == nullptr)
        return;

    const QString client_ip = sc->peerAddress().toString();
    const quint16 client_port = sc->peerPort();

    if (m_clients.size() >= m_max_connections)
    {
        LOG_WARNING() << "连接数达到上限，拒绝新连接 ip =" << client_ip
                      << " 当前 =" << m_clients.size();
        sc->abort();
        sc->deleteLater();
        return;
    }

    if (m_connections_by_ip.value(client_ip) >= m_max_connections_per_ip)
    {
        LOG_WARNING() << "单 IP 连接数达到上限，拒绝新连接 ip =" << client_ip;
        sc->abort();
        sc->deleteLater();
        return;
    }

    // 聊天协议消息很小；开启低延迟/保活并限制读缓冲，避免慢连接吃内存
    sc->setSocketOption(QAbstractSocket::LowDelayOption, 1);
    sc->setSocketOption(QAbstractSocket::KeepAliveOption, 1);
    sc->setReadBufferSize(4LL * 1024 * 1024);

    ClientInfo info;
    info.m_sc = sc;
    info.m_last_activity_ms = QDateTime::currentMSecsSinceEpoch();
    m_clients.insert(sc, info);
    ++m_connections_by_ip[client_ip];

    ServerMetrics::instance().setActiveConnections(m_clients.size());

    LOG_DEBUG() << "与客户端建立连接：" << "ip = " << client_ip << " port = " << client_port;

    connect(sc, &QTcpSocket::readyRead, this, [this, sc]()
    {
        auto it = m_clients.find(sc);
        if (it == m_clients.end())
            return;

        it->m_last_activity_ms = QDateTime::currentMSecsSinceEpoch();
        it->addBuffer(sc->readAll());   // 追加数据到相应客户连接的缓冲区

        while (true)
        {
            // handleMessage 里可能因为背压/非法消息关闭连接，循环里要重新查
            auto client_it = m_clients.find(sc);
            if (client_it == m_clients.end())
                break;

            QByteArray payload;
            auto result = Protocol::readMsgFromBuffer(client_it->getBuffer(), payload);
            if (result == Protocol::MsgReadResult::Incomplete)
                break;

            if (result == Protocol::MsgReadResult::Invalid)
            {
                LOG_DEBUG() << "非法消息，断开客户端连接";
                this->closeConnection(sc);
                break;
            }

            Protocol::MessageData message;
            if (!Protocol::deserializeMessage(payload, message))
            {
                LOG_DEBUG() << "JSON 解析失败， 断开客户端连接";
                this->closeConnection(sc);
                break;
            }

            handleMessage(sc, message);
        }
    });

    connect(sc, &QTcpSocket::disconnected, this, [this, sc]()
    {
        this->closeConnection(sc);
    });
}

void ChatServer::sendMessage(QTcpSocket *sc, const Protocol::MessageData &msg)
{
    const QByteArray frame = Protocol::pack(msg);
    if (!frame.isEmpty())
        sendFrame(sc, frame);
}

bool ChatServer::sendFrame(QTcpSocket *sc, const QByteArray &frame, bool touch_activity)
{
    if (!sc || sc->state() != QAbstractSocket::ConnectedState || frame.isEmpty())
        return false;

    const qint64 pending = sc->bytesToWrite();
    ServerMetrics::instance().recordBufferedBytes(pending);

    if (m_max_write_buffer > 0 && pending > m_max_write_buffer)
    {
        LOG_WARNING() << "客户端发送缓冲过大，断开连接 ip =" << sc->peerAddress().toString()
                      << " pending =" << pending << " 上限 =" << m_max_write_buffer;
        ServerMetrics::instance().recordSlowClient();
        closeConnection(sc);
        return false;
    }

    if (sc->write(frame) < 0)
        return false;

    if (touch_activity)
    {
        auto it = m_clients.find(sc);
        if (it != m_clients.end())
            it->m_last_activity_ms = QDateTime::currentMSecsSinceEpoch();
    }

    return true;
}

void ChatServer::housekeeping()
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();

    if (m_idle_timeout_sec > 0)
    {
        QList<QTcpSocket *> idle;
        const qint64 timeout_ms = static_cast<qint64>(m_idle_timeout_sec) * 1000;

        for (auto it = m_clients.constBegin(); it != m_clients.constEnd(); ++it)
        {
            if (now - it.value().m_last_activity_ms > timeout_ms)
                idle.append(it.key());
        }

        for (QTcpSocket *sc : idle)
        {
            LOG_INFO() << "空闲超时，断开连接 ip =" << sc->peerAddress().toString();
            closeConnection(sc);
        }
    }

    m_rate_limiter.prune(qMax(120, m_auth_window_sec * 2));

    // 重试幂等记录只需覆盖客户端重试窗口；超时清理，避免常驻内存
    constexpr qint64 kRequestMemoTtlMs = 10 * 60 * 1000;
    for (auto it = m_single_request_memos.begin(); it != m_single_request_memos.end();)
    {
        if (now - it->created_ms > kRequestMemoTtlMs)
            it = m_single_request_memos.erase(it);
        else
            ++it;
    }
    for (auto it = m_group_request_memos.begin(); it != m_group_request_memos.end();)
    {
        if (now - it->created_ms > kRequestMemoTtlMs)
            it = m_group_request_memos.erase(it);
        else
            ++it;
    }

    ServerMetrics::instance().setActiveConnections(m_clients.size());
}

// 消息分发
void ChatServer::handleMessage(QTcpSocket *sc, const Protocol::MessageData &msg)
{
    MessageScope scope(Protocol::typeToString(msg.type));

    switch (msg.type)
    {
    case Protocol::MessageType::Register:
        handleRegisterMsg(sc, msg);
        break;

    case Protocol::MessageType::Login:
        handleLoginMsg(sc, msg);
        break;

    case Protocol::MessageType::Account_check:
        handleAccountCheckMsg(sc, msg);
        break;

    case Protocol::MessageType::Single_chat:
        handleSingleChatMsg(sc, msg);
        break;

    case Protocol::MessageType::Friend_list:
        handleFriendListMsg(sc, msg);
        break;

    case Protocol::MessageType::Message_status:
        handleMessageStatusMsg(sc, msg);
        break;

    case Protocol::MessageType::Friend_search:
        handleFriendSearchMsg(sc, msg);
        break;

    case Protocol::MessageType::Friend_request:
        handleFriendRequestMsg(sc, msg);
        break;

    case Protocol::MessageType::Friend_request_reply:
        handleFriendRequestReplyMsg(sc, msg);
        break;

    case Protocol::MessageType::Friend_request_list:
        handleFriendRequestListMsg(sc, msg);
        break;

    case Protocol::MessageType::Friend_delete:
        handleFriendDeleteMsg(sc, msg);
        break;

    case Protocol::MessageType::Friend_settings_update:
        handleFriendSettingsMsg(sc, msg);
        break;

    case Protocol::MessageType::Friend_profile:
        handleFriendProfileMsg(sc, msg);
        break;

    case Protocol::MessageType::Profile_update:
        handleProfileUpdateMsg(sc, msg);
        break;

    case Protocol::MessageType::Typing:
        handleTypingMsg(sc, msg);
        break;

    case Protocol::MessageType::Group_create:
        handleGroupCreateMsg(sc, msg);
        break;

    case Protocol::MessageType::Group_request_list:
        handleGroupRequestListMsg(sc, msg);
        break;

    case Protocol::MessageType::Group_request_reply:
        handleGroupRequestReplyMsg(sc, msg);
        break;

    case Protocol::MessageType::Group_list:
        sendGroupList(sc);
        break;

    case Protocol::MessageType::Group_chat:
        handleGroupChatMsg(sc, msg);
        break;

    case Protocol::MessageType::Group_member_list:
        handleGroupMemberListMsg(sc, msg);
        break;

    case Protocol::MessageType::Group_nickname_set:
        handleGroupNicknameSetMsg(sc, msg);
        break;

    case Protocol::MessageType::Group_rename:
        handleGroupRenameMsg(sc, msg);
        break;

    case Protocol::MessageType::Group_invite:
        handleGroupInviteMsg(sc, msg);
        break;

    case Protocol::MessageType::Group_leave:
        handleGroupLeaveMsg(sc, msg);
        break;

    case Protocol::MessageType::Group_remove_member:
        handleGroupRemoveMemberMsg(sc, msg);
        break;

    case Protocol::MessageType::Group_transfer_owner:
        handleGroupTransferOwnerMsg(sc, msg);
        break;

    case Protocol::MessageType::Group_dissolve:
        handleGroupDissolveMsg(sc, msg);
        break;

    case Protocol::MessageType::File_upload_begin:
        handleFileUploadBeginMsg(sc, msg);
        break;

    case Protocol::MessageType::File_upload_chunk:
        handleFileUploadChunkMsg(sc, msg);
        break;

    case Protocol::MessageType::File_download:
        handleFileDownloadMsg(sc, msg);
        break;

    default:
        break;
    }

}











// 按 user_id 查找在线连接；找不到返回 nullptr
QTcpSocket *ChatServer::findSocketByUserId(qint64 user_id) const
{
    if (user_id <= 0)
        return nullptr;

    QTcpSocket *sc = m_socket_by_user.value(user_id, nullptr);
    if (sc != nullptr && m_clients.contains(sc))
        return sc;

    return nullptr;
}
