#pragma once

#include "sessiongateway.h"
#include "requestmemo.h"

class MessageService
{
public:
    explicit MessageService(SessionGateway &gateway) : m_gateway(gateway) {}
    void prune(qint64 now) { pruneMemos(m_single_request_memos, now); }
    void deliverOfflineMessages(QTcpSocket *sc, qint64 user_id);
    void handleSingleChatMsg(QTcpSocket *sc, const Protocol::MessageData &msg);
    void handleMessageStatusMsg(QTcpSocket *sc, const Protocol::MessageData &msg);

private:
    SessionGateway &m_gateway;
    QHash<QString, RequestMemo> m_single_request_memos;
};
