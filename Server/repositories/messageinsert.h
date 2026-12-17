#pragma once

#include <QString>

struct MessageWrite
{
    qint64 senderId;
    qint64 targetId;
    QString body;
    int kind;
    qint64 createdAt;
    QString requestId;
    QString fileName;
    qint64 fileSize = 0;
};

enum class MessageSaveStatus { Inserted, Duplicate, Conflict, Failed };

struct MessageSaveResult
{
    MessageSaveStatus status = MessageSaveStatus::Failed;
    qint64 messageId = 0;
    qint64 createdAt = 0;

    bool success() const
    {
        return status == MessageSaveStatus::Inserted || status == MessageSaveStatus::Duplicate;
    }
};

namespace MessageInsert {
enum class Channel { Direct, Group };

// 由仓储在事务内调用，提交后才能对外返回成功。
MessageSaveResult insertOnce(Channel channel, const MessageWrite &message);
}
