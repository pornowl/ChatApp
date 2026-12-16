#pragma once
#include "protocol.h"
#include <functional>

// 返回网络层生成的请求 ID，空字符串表示未发送。
using RequestSender = std::function<QString(Protocol::MessageType, const QJsonObject &)>;
