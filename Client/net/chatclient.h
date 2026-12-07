#ifndef CHATCLIENT_H
#define CHATCLIENT_H

#include <QTcpSocket>
#include <QNetworkProxy>
#include <QTimer>
#include <QJsonObject>
#include <QJsonDocument>
#include <QUuid>
#include "protocol.h"

class ChatClient: public QTcpSocket
{
    Q_OBJECT

public:
    explicit ChatClient(QObject *parent = nullptr);
    ~ChatClient() {}

    void connectToServer();
    void closeConnection();

    // 发送消息；返回本次请求的 request_id（服务端回执会原样带回，用来认领本地那条）
    QString sendMessage(const Protocol::MessageType type, const QJsonObject &data);
    // void sendRegisterMsg(const QJsonObject &data);
    // void sendLoginMsg(const QJsonObject &data);
    // void sendLogoutMsg(const QJsonObject &data);
    // void sendSingleChatMsg(const QJsonObject &data);
    // void sendGroupChatMsg(const QJsonObject &data);

signals:
    void messageReceived(const Protocol::MessageData &msg); // 通知ui

private:
    bool m_is_connected;
    QString m_server_ip;
    quint16 m_server_port;
    QByteArray m_buffer;
};

#endif // CHATCLIENT_H
