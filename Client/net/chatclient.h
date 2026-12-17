#ifndef CHATCLIENT_H
#define CHATCLIENT_H

#include <QSslConfiguration>
#include <QSslSocket>
#include <QNetworkProxy>
#include <QTimer>
#include <QJsonObject>
#include <QJsonDocument>
#include <QUuid>

#include "protocol.h"

class ChatClient : public QSslSocket
{
    Q_OBJECT

public:
    explicit ChatClient(QObject *parent = nullptr);
    ~ChatClient() override;

    void connectToServer();
    void connectToEndpoint(const QString &host, quint16 port);
    QString serverHost() const { return m_server_ip; }
    quint16 serverPort() const { return m_server_port; }
    void closeConnection();
    void setTransferReadPaused(bool paused);

    // 登录成功后由 LoginWindow 调用；token 用于断线重连
    void setSession(const QString &account, const QString &token);
    void clearSession();
    bool sessionReady() const { return hasSession() && isEncrypted() && !m_reconnecting; }
    bool hasSession() const { return m_logged_in && !m_token.isEmpty(); }

    // 发送消息；返回本次请求的 request_id。重试时传入同一个 request_id，
    // 服务端据此做幂等处理，避免重复入库/投递。
    QString sendMessage(const Protocol::MessageType type, const QJsonObject &data,
                        const QString &request_id = QString());

signals:
    void messageReceived(const Protocol::MessageData &msg);
    void connectionLost();
    void sessionRestored();
    void sessionExpired(const QString &reason);
    void connectionError(const QString &message);

private:
    void processIncoming();
    void scheduleIncoming();
    void loadTlsConfiguration();
    void scheduleReconnect();
    void sendTokenLogin();
    void handleLoginMessage(const Protocol::MessageData &msg);

private:
    bool m_is_connected = false;
    QString m_server_ip;
    quint16 m_server_port = 8888;
    QByteArray m_buffer;
    bool m_readPaused = false;
    bool m_readScheduled = false;

    QTimer m_reconnect_timer;
    QString m_account;
    QString m_token;
    bool m_logged_in = false;
    bool m_reconnecting = false;
    bool m_manual_close = false;
    int m_reconnect_attempt = 0;

    bool m_tls_insecure = false;
    QString m_tls_ca;
};

#endif // CHATCLIENT_H
