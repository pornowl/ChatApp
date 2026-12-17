#pragma once

#include "sessiongateway.h"

// 独立文件连接只继承当前聊天会话的用户身份，不进行第二次登录。
class FileChannelService
{
public:
    explicit FileChannelService(SessionGateway &gateway) : m_gateway(gateway) {}

    enum class Action { Dispatch, Handled, Disconnect };
    Action route(QTcpSocket *socket, const Protocol::MessageData &msg);
    QTcpSocket *detach(QTcpSocket *socket);

private:
    SessionGateway &m_gateway;
};
