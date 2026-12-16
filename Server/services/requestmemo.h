#pragma once

#include <QHash>
#include <QString>

struct RequestMemo
{
    qint64 msg_id = 0;
    qint64 ts = 0;
    qint64 created_ms = 0;
};

inline void pruneMemos(QHash<QString, RequestMemo> &memos, qint64 now)
{
    constexpr qint64 ttl = 10 * 60 * 1000;
    memos.removeIf([now](auto it) { return now - it->created_ms > ttl; });
}
