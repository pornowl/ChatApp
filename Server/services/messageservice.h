#pragma once

#include "sessiongateway.h"

class MessageService
{
public:
    explicit MessageService(SessionGateway &gateway) : m_gateway(gateway) {}
    void deliverOfflineMessages(QTcpSocket *sc, qint64 user_id);
    void handleSingleChatMsg(QTcpSocket *sc, const Protocol::MessageData &msg);
    void handleMessageStatusMsg(QTcpSocket *sc, const Protocol::MessageData &msg);

private:
    void sendPendingBatch(QTcpSocket *socket, qint64 userId);
    void sendReceipts(QTcpSocket *socket, qint64 userId);
    SessionGateway &m_gateway;
};
