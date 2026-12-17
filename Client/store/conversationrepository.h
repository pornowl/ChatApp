#pragma once

#include "localdatabase.h"
#include "localmodels.h"

class ConversationRepository
{
public:
    explicit ConversationRepository(const LocalDatabase &database) : m_database(database) {}
    bool isOpen() const { return m_database.isOpen(); }

    // 删除一个会话的本地消息和会话行（服务端不动）
    bool deleteConversation(int peer_type, qint64 peer_id);

    // 按最后消息时间降序取全部会话
    QList<LocalConversation> conversations(bool *ok = nullptr) const;

    // 更新/创建会话行（收到好友列表、收到消息时调用）
    bool upsertConversation(int peer_type, qint64 peer_id, const QString &name);

private:
    const LocalDatabase &m_database;
};
