#pragma once

#include "protocol.h"

// 发送超时是本地判断，迟到的成功回执仍可将失败消息推进到已发送。
namespace MessageStateMachine {
constexpr int Failed = -1;
constexpr int Sending = 0;
constexpr int Sent = int(Protocol::MessageState::Sent);
constexpr int Delivered = int(Protocol::MessageState::Delivered);
constexpr int Read = int(Protocol::MessageState::Read);

inline bool canTransition(int current, int next)
{
    if (next == Failed)
        return current == Sending;
    if (next == Sent)
        return current == Sending || current == Failed;
    return (next == Delivered || next == Read) && current >= Sent && current < next;
}
}
