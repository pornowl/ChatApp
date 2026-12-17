// 会话与基础设施：连接准入/空闲回收、消息分发、发送背压。
#include "chatserver.h"
#include "serverdatabase.h"
#include "logger.h"
#include "servermetrics.h"
#include "requestdispatcher.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QStandardPaths>
#include <QSslCertificate>
#include <QSslError>
#include <QSslKey>
#include <QSslSocket>
#include <QTimer>

ChatServer::ChatServer(QObject *parent, quint16 port) : QSslServer(parent), m_services(*this)
{
    initServer(port);   // 构造时初始化

    m_services.files.start(m_data_dir);
    loadLimits();
    connect(&m_services.auth, &AuthService::loggedIn, this, &ChatServer::onLoggedIn);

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

void ChatServer::onLoggedIn(QTcpSocket *socket, qint64 userId)
{
    m_services.profile.broadcastPresence(userId, true);
    m_services.messages.deliverOfflineMessages(socket, userId);
    m_services.groups.deliverOfflineGroupMessages(socket, userId);
    m_services.friends.deliverPendingFriendRequests(socket, userId);
    m_services.groups.deliverPendingGroupRequests(socket, userId);
}

void ChatServer::loadLimits()
{
    auto env_int = [](const char *name, int fallback, int min_value, int max_value)
    {
        bool ok = false;
        const int value = qEnvironmentVariableIntValue(name, &ok);
        return ok ? qBound(min_value, value, max_value) : fallback;
    };

    m_max_connections = env_int("MYCHAT_MAX_CONNECTIONS", 1000, 1, 100000);
    m_max_connections_per_ip = env_int("MYCHAT_MAX_CONNECTIONS_PER_IP", 50, 1, 10000);
    m_idle_timeout_sec = env_int("MYCHAT_IDLE_TIMEOUT_SEC", 600, 0, 86400);

    bool ok = false;
    const qint64 write_buffer = qEnvironmentVariable("MYCHAT_MAX_WRITE_BUFFER").toLongLong(&ok);
    m_max_write_buffer = ok ? qBound<qint64>(64 * 1024, write_buffer, 256LL * 1024 * 1024)
                            : 4LL * 1024 * 1024;

    LOG_INFO() << "limits: max_conns=" << m_max_connections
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

void ChatServer::initServer(quint16 port)
{
    // 数据库放 %APPDATA%\MyChat\ChatServer：安装目录只读也能跑
    // 设了 MYCHAT_DATA_DIR 就用它（便携模式 / 测试用）
    QString data_dir = qEnvironmentVariable("MYCHAT_DATA_DIR");
    if (data_dir.isEmpty())
        data_dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    if (data_dir.isEmpty())
        data_dir = QCoreApplication::applicationDirPath();
    QDir().mkpath(data_dir);
    m_data_dir = data_dir;
    LOG_INFO() << "文件目录:" << m_data_dir + QStringLiteral("/files");
    if (!ServerDatabase::open(data_dir))
        return;

    if (!setupTls())
        return;

    // 启动监听
    if (!listen(port ? QHostAddress::AnyIPv4 : QHostAddress::LocalHost, port))
    {
        LOG_CRITICAL() << "服务器监听失败:" << errorString();
        return;
    }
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

    m_services.files.cleanupFileSessionsForSocket(sc);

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

        auto *fileSocket = m_services.channels.detach(sc);
        m_clients.erase(it);
        if (fileSocket)
            closeConnection(fileSocket);

        if (went_offline)
            m_services.profile.broadcastPresence(user_id, false);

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

    connect(sc, &QTcpSocket::readyRead, this, [this, sc]() { readPendingMessages(sc); });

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
            const auto file = m_clients.constFind(it->fileSocket);
            if (file != m_clients.cend() && now - file->m_last_activity_ms <= timeout_ms)
                continue;
            if (now - it.value().m_last_activity_ms > timeout_ms)
                idle.append(it.key());
        }

        for (QTcpSocket *sc : idle)
        {
            LOG_INFO() << "空闲超时，断开连接 ip =" << sc->peerAddress().toString();
            closeConnection(sc);
        }
    }

    m_services.auth.prune();

    ServerMetrics::instance().setActiveConnections(m_clients.size());
}

// 消息分发
void ChatServer::readPendingMessages(QTcpSocket *sc)
{
    auto it = m_clients.find(sc);
    if (it == m_clients.end() || it->readScheduled)
        return;

    it->m_last_activity_ms = QDateTime::currentMSecsSinceEpoch();
    // 文件分片每轮只处理一帧，避免连续大包占满服务器事件循环。
    // 消息处理可能关闭连接，每轮重新获取会话。
    while ((it = m_clients.find(sc)) != m_clients.end())
    {
        Protocol::MessageData message;
        const auto result = it->input.next(message);
        if (result == Protocol::MsgReadResult::Incomplete)
        {
            if (!sc->bytesAvailable())
                return;
            const auto bytes = sc->read(256 * 1024);
            if (bytes.isEmpty())
                return;
            it->input.append(bytes);
            continue;
        }
        if (result == Protocol::MsgReadResult::Invalid)
        {
            LOG_DEBUG() << "非法消息，断开客户端连接";
            closeConnection(sc);
            return;
        }
        handleMessage(sc, message);
        if (message.type == Protocol::MessageType::File_upload_chunk && connected(sc))
        {
            session(sc).readScheduled = true;
            QTimer::singleShot(0, sc, [this, sc] {
                if (!connected(sc))
                    return;
                session(sc).readScheduled = false;
                readPendingMessages(sc);
            });
            return;
        }
    }
}

void ChatServer::handleMessage(QTcpSocket *sc, const Protocol::MessageData &msg)
{
    MessageScope scope(Protocol::typeToString(msg.type));

    const auto action = m_services.channels.route(sc, msg);
    if (action == FileChannelService::Action::Disconnect)
        return closeConnection(sc);
    if (action == FileChannelService::Action::Dispatch)
        RequestDispatcher<ServerServices>::dispatch(m_services, sc, msg);
}
