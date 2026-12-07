#include "chatclient.h"
#include <QSettings>
#include <QCoreApplication>

ChatClient::ChatClient(QObject *parent)
    : QTcpSocket(parent)
{
    m_is_connected = false;
    m_buffer.clear();
    QSettings settings(QCoreApplication::applicationDirPath() + "/config.ini", QSettings::IniFormat);

    m_server_ip = settings.value("server/ip", "127.0.0.1").toString();
    m_server_port = settings.value("server/port", 8888).toUInt();

    if (settings.allKeys().isEmpty()) {
        settings.setValue("server/ip", m_server_ip);
        settings.setValue("server/port", m_server_port);
    }

   this->setProxy(QNetworkProxy::NoProxy);  // 不走代理，后续走代理需要注释

    connect(this, &QTcpSocket::connected, this, [this]()
    {
        m_is_connected = true;
        qDebug() << "服务器连接成功：" << m_server_ip << " " << m_server_port;
    });

    connect(this, &QTcpSocket::errorOccurred, this, [this](QAbstractSocket::SocketError err)
    {
        qDebug() << "socket error:"  << err << errorString();
    });

    connect(this, &QTcpSocket::readyRead, this, [this]()
    {
        QByteArray data = this->readAll();
        m_buffer.append(data);
        while (true)
        {
            QByteArray payload;
            auto result = Protocol::readMsgFromBuffer(m_buffer, payload);

            if (result == Protocol::MsgReadResult::Incomplete)
                break;

            if (result == Protocol::MsgReadResult::Invalid)
            {
                qDebug() << "非法消息，断开服务端连接";
                this->closeConnection();
                break;
            }

            Protocol::MessageData message;
            if (!Protocol::deserializeMessage(payload, message))
            {
                qDebug() << "JSON 解析失败， 断开服务端连接";
                this->closeConnection();
                break;
            }

            emit messageReceived(message);

        }   // 处理连续多条消息
    });
}

void ChatClient::connectToServer()
{
    if (state() != QAbstractSocket::UnconnectedState)
        return;

    connectToHost(m_server_ip, m_server_port);

    // 5 秒连不上就放弃，不等系统默认的 ~21 秒
    QTimer::singleShot(5000, this, [this]() {
        if (state() == QAbstractSocket::HostLookupState ||
            state() == QAbstractSocket::ConnectingState) {
            qDebug() << "connect timeout:" << m_server_ip << m_server_port;
            abort();
        }
    });
}

void ChatClient::closeConnection()
{
    this->disconnectFromHost();
    m_buffer.clear();
}

QString ChatClient::sendMessage(const Protocol::MessageType type, const QJsonObject &data)
{
    if (this->state() != QAbstractSocket::ConnectedState)
        return QString();

    Protocol::MessageData msg;
    msg.type = type;
    msg.request_id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    msg.data = data;

    QByteArray frame = Protocol::pack(msg);
    this->write(frame);

    return msg.request_id;
}