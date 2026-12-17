#pragma once

#include "protocol.h"
#include "messageinsert.h"

namespace GroupMessageRepository {
struct GroupCursor {
    qint64 group_id;
    qint64 last_msg_id;
};

MessageSaveResult saveOnce(const MessageWrite &message, const QList<qint64> &onlineIds = {});
qint64 save(qint64 groupId, qint64 senderId, const QString &body, int kind,
            qint64 timestamp, const QList<qint64> &confirmedIds);
QList<GroupCursor> cursors(qint64 userId);
QList<Protocol::GroupChatPush> after(qint64 groupId, qint64 last);
QList<Protocol::GroupChatPush> pending(qint64 userId, int limit, qint64 after = 0, bool *ok = nullptr);
bool acknowledge(qint64 groupId, qint64 userId, qint64 messageId);
bool advance(qint64 groupId, qint64 userId, qint64 last);
}
