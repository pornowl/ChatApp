#pragma once

#include "protocol.h"

// 每个连接独立保留未读字节，每次最多解析一条消息。
class MessageStream
{
public:
    void append(const QByteArray &bytes) { buffer.append(bytes); }

    Protocol::MsgReadResult next(Protocol::MessageData &message)
    {
        QByteArray payload;
        const auto result = Protocol::readMsgFromBuffer(buffer, payload);
        if (result != Protocol::MsgReadResult::Complete)
            return result;

        return Protocol::deserializeMessage(payload, message)
            ? result : Protocol::MsgReadResult::Invalid;
    }

private:
    QByteArray buffer;
};
