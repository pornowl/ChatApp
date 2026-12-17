#include "chatclient.h"

#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QSettings>
#include <QStandardPaths>
#include <QSslCertificate>
#include <QSslError>

namespace
{
bool envFlag(const char *name)
{
    const QString value = qEnvironmentVariable(name).trimmed().toLower();
    return value == QStringLiteral("1") || value == QStringLiteral("true")
           || value == QStringLiteral("yes") || value == QStringLiteral("on");
}
}   // namespace

ChatClient::ChatClient(QObject *parent)
    : QSslSocket(parent)
{
    m_buffer.clear();

    QSettings settings(QCoreApplication::applicationDirPath() + "/config.ini",
                       QSettings::IniFormat);

    m_server_ip = settings.value("server/ip", "127.0.0.1").toString();
    m_server_port = settings.value("server/port", 8888).toUInt();

    if (settings.allKeys().isEmpty())
    {
        settings.setValue("server/ip", m_server_ip);
        settings.setValue("server/port", m_server_port);
        settings.setValue("tls/ca", QString());
        settings.setValue("tls/insecure", false);
    }

    setProxy(QNetworkProxy::NoProxy);

    m_reconnect_timer.setSingleShot(true);
    connect(&m_reconnect_timer, &QTimer::timeout, this, &ChatClient::connectToServer);

    connect(this, &QSslSocket::connected, this, [this]()
    {
        qDebug() << "TCP 已连接，等待 TLS 握手：" << m_server_ip << m_server_port;
    });

    connect(this, &QSslSocket::encrypted, this, [this]()
    {
        m_is_connected = true;
        qInfo() << "TLS 握手完成：" << sessionProtocol() << sslLibraryVersionString();

        if (m_reconnecting || (m_logged_in && !m_token.isEmpty()))
        {
            m_reconnecting = true;
            sendTokenLogin();
        }
    });

    connect(this, &QSslSocket::sslErrors, this,
            [this](const QList<QSslError> &errors)
            {
                for (const QSslError &error : errors)
                    qWarning() << "TLS 证书错误:" << error.errorString();

                if (m_tls_insecure)
                {
                    qWarning() << "MYCHAT_TLS_INSECURE 已开启：仅用于本地开发，忽略证书校验";
                    ignoreSslErrors();
                }
                else if (!errors.isEmpty())
                {
                    emit connectionError(QStringLiteral("TLS 证书校验失败：%1")
                                             .arg(errors.first().errorString()));
                }
            });

    connect(this, &QSslSocket::errorOccurred, this,
            [this](QAbstractSocket::SocketError error)
            {
                qWarning() << "socket error:" << error << errorString();
                if (error == QAbstractSocket::SslHandshakeFailedError)
                    emit connectionError(QStringLiteral("TLS 握手失败：%1").arg(errorString()));
            });

    connect(this, &QSslSocket::disconnected, this, [this]()
    {
        // 旧连接断开信号可能在重连成功后迟到；此时当前 socket 已经重新连上
        if (state() != QAbstractSocket::UnconnectedState)
            return;

        m_is_connected = false;
        m_buffer.clear();

        if (!m_logged_in || m_manual_close || m_token.isEmpty())
            return;

        if (!m_reconnecting)
        {
            m_reconnecting = true;
            emit connectionLost();
        }

        scheduleReconnect();
    });

    setReadBufferSize(2 * 1024 * 1024);
    connect(this, &QSslSocket::readyRead, this, &ChatClient::scheduleIncoming);
}

void ChatClient::setTransferReadPaused(bool paused)
{
    m_readPaused = paused;
    if (!paused)
        scheduleIncoming();
}

void ChatClient::scheduleIncoming()
{
    if (m_readPaused || m_readScheduled)
        return;
    m_readScheduled = true;
    QTimer::singleShot(0, this, [this] {
        m_readScheduled = false;
        processIncoming();
    });
}

void ChatClient::processIncoming()
{
    // 先消费已有的完整帧。每轮最多解析一片附件，让出事件循环处理输入和绘制。
    for (int i = 0; i < 32 && !m_readPaused; ++i)
    {
        QByteArray payload;
        const auto result = Protocol::readMsgFromBuffer(m_buffer, payload);
        if (result == Protocol::MsgReadResult::Incomplete)
        {
            if (!bytesAvailable())
                return;
            const auto bytes = read(256 * 1024);
            if (bytes.isEmpty())
                return;
            m_buffer.append(bytes);
            continue;
        }

        Protocol::MessageData message;
        if (result == Protocol::MsgReadResult::Invalid || !Protocol::deserializeMessage(payload, message))
        {
            qWarning() << "非法消息，断开服务器连接";
            closeConnection();
            return;
        }
        handleLoginMessage(message);
        emit messageReceived(message);
        if (message.type == Protocol::MessageType::File_download_chunk)
            break;
    }
    scheduleIncoming();
}

ChatClient::~ChatClient()
{
    // QSslSocket 基类析构时仍可能发出 disconnected，此时重连定时器等成员已销毁。
    QObject::disconnect(this, nullptr, this, nullptr);
    closeConnection();
}

void ChatClient::loadTlsConfiguration()
{
    QSettings settings(QCoreApplication::applicationDirPath() + "/config.ini",
                       QSettings::IniFormat);

    m_tls_ca = qEnvironmentVariable("MYCHAT_TLS_CA").trimmed();
    if (m_tls_ca.isEmpty())
        m_tls_ca = settings.value("tls/ca").toString().trimmed();

    // 同机开发：客户端和服务器数据目录相邻，自动找服务器生成的证书
    if (m_tls_ca.isEmpty())
    {
        const QString client_data = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
        const QString candidate = QFileInfo(client_data + "/../ChatServer/certs/server.crt")
                                      .absoluteFilePath();
        if (QFileInfo::exists(candidate))
            m_tls_ca = candidate;
    }

    m_tls_insecure = envFlag("MYCHAT_TLS_INSECURE")
                     || settings.value("tls/insecure", false).toBool();

    QSslConfiguration config = QSslConfiguration::defaultConfiguration();
    config.setProtocol(QSsl::TlsV1_2OrLater);

    if (m_tls_insecure)
    {
        config.setPeerVerifyMode(QSslSocket::VerifyNone);
    }
    else
    {
        config.setPeerVerifyMode(QSslSocket::VerifyPeer);

        if (!m_tls_ca.isEmpty())
        {
            const QList<QSslCertificate> certs = QSslCertificate::fromPath(m_tls_ca, QSsl::Pem);
            if (certs.isEmpty())
                qWarning() << "无法读取 CA 证书:" << m_tls_ca;
            else
                config.addCaCertificates(certs);
        }
    }

    setSslConfiguration(config);
}

void ChatClient::connectToEndpoint(const QString &host, quint16 port)
{
    if (state() != QAbstractSocket::UnconnectedState)
        return;
    m_server_ip = host;
    m_server_port = port;
    connectToServer();
}

void ChatClient::connectToServer()
{
    if (state() != QAbstractSocket::UnconnectedState)
    {
        if (m_reconnecting)
            scheduleReconnect();
        return;
    }

    m_manual_close = false;
    loadTlsConfiguration();

    qDebug() << "连接服务器(TLS):" << m_server_ip << m_server_port
             << " CA:" << (m_tls_ca.isEmpty() ? QStringLiteral("<system>") : m_tls_ca)
             << " insecure:" << m_tls_insecure;

    connectToHostEncrypted(m_server_ip, m_server_port);

    // 连接 + TLS 握手总超时；避免一直卡在 ConnectingState
    QTimer::singleShot(8000, this, [this]()
    {
        if (state() == QAbstractSocket::HostLookupState
            || state() == QAbstractSocket::ConnectingState
            || (state() == QAbstractSocket::ConnectedState && !isEncrypted()))
        {
            qWarning() << "TLS 连接超时:" << m_server_ip << m_server_port;
            emit connectionError(QStringLiteral("连接服务器超时"));
            abort();
            if (m_reconnecting)
                scheduleReconnect();
        }
    });
}

void ChatClient::closeConnection()
{
    m_manual_close = true;
    m_reconnect_timer.stop();

    m_is_connected = false;
    m_logged_in = false;
    m_reconnecting = false;
    m_token.clear();
    m_buffer.clear();

    disconnectFromHost();
}

void ChatClient::setSession(const QString &account, const QString &token)
{
    m_account = account;
    m_token = token;
    m_logged_in = true;
    m_reconnecting = false;
    m_manual_close = false;
    m_reconnect_attempt = 0;
}

void ChatClient::clearSession()
{
    m_account.clear();
    m_token.clear();
    m_logged_in = false;
    m_reconnecting = false;
}

void ChatClient::scheduleReconnect()
{
    if (m_reconnect_timer.isActive())
        return;

    const int delay = qMin(30000, 1000 << qMin(m_reconnect_attempt, 4));
    ++m_reconnect_attempt;
    qInfo() << "连接断开，" << delay << "ms 后重连（第" << m_reconnect_attempt << "次）";
    m_reconnect_timer.start(delay);
}

void ChatClient::sendTokenLogin()
{
    if (m_account.isEmpty() || m_token.isEmpty())
        return;

    Protocol::LoginRequest req;
    req.account = m_account;
    req.token = m_token;

    if (sendMessage(Protocol::MessageType::Login, req.toJson()).isEmpty())
        qWarning() << "token 登录发送失败";
}

void ChatClient::handleLoginMessage(const Protocol::MessageData &msg)
{
    if (msg.type != Protocol::MessageType::Login)
        return;

    const auto res = Protocol::LoginResponse::fromJson(msg.data);
    if (!res)
        return;

    if (res->ok && !res->token.isEmpty())
        m_token = res->token;

    if (!m_reconnecting)
        return;

    if (res->ok)
    {
        m_logged_in = true;
        m_reconnecting = false;
        m_reconnect_attempt = 0;
        qInfo() << "token 重连成功";
        emit sessionRestored();
    }
    else
    {
        m_logged_in = false;
        m_reconnecting = false;
        m_token.clear();
        m_reconnect_timer.stop();
        qWarning() << "token 重连失败:" << res->err;
        emit sessionExpired(res->err);

        // 当前连接没有通过 token 认证，断开，避免继续发无效请求
        disconnectFromHost();
    }
}

QString ChatClient::sendMessage(const Protocol::MessageType type, const QJsonObject &data,
                                const QString &request_id)
{
    if (state() != QAbstractSocket::ConnectedState || !isEncrypted())
        return QString();

    Protocol::MessageData msg;
    msg.type = type;
    msg.request_id = request_id.isEmpty()
                         ? QUuid::createUuid().toString(QUuid::WithoutBraces)
                         : request_id;
    msg.data = data;

    const QByteArray frame = Protocol::pack(msg);
    if (frame.isEmpty())
        return QString();

    if (write(frame) != frame.size())
        return {};
    return msg.request_id;
}
