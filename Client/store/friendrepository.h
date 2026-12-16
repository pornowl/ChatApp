#pragma once

#include "localdatabase.h"
#include "protocol.h"

class FriendRepository
{
public:
    explicit FriendRepository(const LocalDatabase &database) : m_database(database) {}
    bool isOpen() const { return m_database.isOpen(); }

    // 好友资料本地缓存：好友列表仍从服务端拉取，这里只负责消息渲染
    bool upsertUserProfiles(const QList<Protocol::FriendInfo> &friends);

    bool userProfile(qint64 uid, Protocol::FriendInfo &out) const;

    bool updateFriendSettings(qint64 uid, const QString &remark, bool muted, bool blocked);

private:
    const LocalDatabase &m_database;
};
