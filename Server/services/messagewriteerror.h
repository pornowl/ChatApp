#pragma once

#include "repositories/messageinsert.h"
#include "sessiongateway.h"

inline void reportMessageWriteError(SessionGateway &gateway, QTcpSocket *socket,
                                    const QString &requestId, MessageSaveStatus status)
{
    Protocol::OperationResult result;
    if (requestId.trimmed().isEmpty())
        result.message = QStringLiteral("消息发送失败，缺少请求 ID");
    else if (status == MessageSaveStatus::Conflict)
        result.message = QStringLiteral("消息发送失败，同一请求 ID 对应不同消息");
    else
        return; // 落库异常保留原有超时重试策略，不提前结束客户端重试。
    gateway.sendMessage(socket, {Protocol::MessageType::Operation_result, requestId, result.toJson()});
}
