#pragma once

#include "services/serverservices.h"
#include <QSslServer>
#include <QSslConfiguration>
#include <QTimer>

class ChatServer : public QSslServer, private SessionGateway
{
    Q_OBJECT
public:
    explicit ChatServer(QObject *parent = nullptr, quint16 port = 8888);
    bool isReady() const { return m_tls_ready && isListening(); }

private:
    void initServer(quint16 port);
    void loadLimits();
    bool setupTls();
    void handleNewClient();
    void closeConnection(QTcpSocket *sc);
    void housekeeping();
    void readPendingMessages(QTcpSocket *sc);
    void handleMessage(QTcpSocket *sc, const Protocol::MessageData &msg);
    void onLoggedIn(QTcpSocket *socket, qint64 userId);
    void sendMessage(QTcpSocket *sc, const Protocol::MessageData &msg) override;
    bool sendFrame(QTcpSocket *sc, const QByteArray &frame, bool touch_activity = true) override;

    ServerServices m_services;
    QString m_data_dir;
    // TLS
    bool m_tls_ready = false;
    QSslConfiguration m_ssl_config;
    QString m_tls_cert_path;
    QString m_tls_key_path;

    // 连接限制 / 空闲超时 / 发送背压
    QHash<QString, int> m_connections_by_ip;
    QTimer m_housekeeping_timer;
    int m_max_connections = 1000;
    int m_max_connections_per_ip = 50;
    int m_idle_timeout_sec = 600;
    qint64 m_max_write_buffer = 4LL * 1024 * 1024;
};
