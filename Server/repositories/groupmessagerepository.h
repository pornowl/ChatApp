#pragma once

#include "protocol.h"

namespace GroupMessageRepository {
struct GroupCursor {
    qint64 group_id;
    qint64 last_msg_id;
};

qint64 save(qint64 groupId, qint64 senderId, const QString &body, int kind,
            qint64 timestamp, const QList<qint64> &online_ids);
QList<GroupCursor> cursors(qint64 userId);
QList<Protocol::GroupChatPush> after(qint64 groupId, qint64 last);
bool advance(qint64 groupId, qint64 userId, qint64 last);
}
