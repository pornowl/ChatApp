#pragma once

#include "sessiongateway.h"

class FriendService
{
public:
    explicit FriendService(SessionGateway &gateway) : m_gateway(gateway) {}
    void deliverPendingFriendRequests(QTcpSocket *sc, qint64 user_id);
    void handleFriendListMsg(QTcpSocket *sc, const Protocol::MessageData &msg);
    void handleFriendSearchMsg(QTcpSocket *sc, const Protocol::MessageData &msg);
    void handleFriendRequestMsg(QTcpSocket *sc, const Protocol::MessageData &msg);
    void handleFriendRequestListMsg(QTcpSocket *sc, const Protocol::MessageData &msg);
    void handleFriendRequestReplyMsg(QTcpSocket *sc, const Protocol::MessageData &msg);
    void handleFriendDeleteMsg(QTcpSocket *sc, const Protocol::MessageData &msg);
    void handleFriendProfileMsg(QTcpSocket *sc, const Protocol::MessageData &msg);
    void handleFriendSettingsMsg(QTcpSocket *sc, const Protocol::MessageData &msg);

private:
    void sendFriendList(QTcpSocket *sc);

    SessionGateway &m_gateway;
};
