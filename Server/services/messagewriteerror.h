#pragma once

#include "repositories/messageinsert.h"
#include "sessiongateway.h"

inline void reportOperationError(SessionGateway &gateway, QTcpSocket *socket, const QString &requestId,
                                 const QString &message, bool retryable = false)
{
    const Protocol::OperationResult result{false, message, retryable};
    gateway.sendMessage(socket, {Protocol::MessageType::Operation_result, requestId, result.toJson()});
}

inline void reportMessageWriteError(SessionGateway &gateway, QTcpSocket *socket,
                                    const QString &requestId, MessageSaveStatus status)
{
    if (requestId.trimmed().isEmpty())
        return reportOperationError(gateway, socket, requestId, QStringLiteral("消息发送失败，缺少请求 ID"));
    if (status == MessageSaveStatus::Conflict)
        return reportOperationError(gateway, socket, requestId, QStringLiteral("消息发送失败，同一请求 ID 对应不同消息"));
    reportOperationError(gateway, socket, requestId, QStringLiteral("服务端数据库暂时不可用，消息尚未确认"), true);
}
