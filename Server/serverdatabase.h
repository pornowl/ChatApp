#pragma once

#include <QString>

namespace ServerDatabase {
bool open(const QString &dataDirectory);
// MessageStore 和 TokenStore 共用主线程的默认连接。
bool initializeSchema();
}
