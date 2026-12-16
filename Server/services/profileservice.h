#pragma once

#include "sessiongateway.h"
class GroupService;

class ProfileService
{
public:
    explicit ProfileService(SessionGateway &gateway, GroupService &groups) : m_gateway(gateway), m_groups(groups) {}
    void broadcastPresence(qint64 user_id, bool online);
    void handleProfileUpdateMsg(QTcpSocket *sc, const Protocol::MessageData &msg);
    void handleTypingMsg(QTcpSocket *sc, const Protocol::MessageData &msg);

private:
    void broadcastProfileUpdated(qint64 user_id);

    SessionGateway &m_gateway;
    GroupService &m_groups;
};
