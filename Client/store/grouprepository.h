#pragma once

#include "localdatabase.h"
#include "protocol.h"

class GroupRepository
{
public:
    explicit GroupRepository(const LocalDatabase &database) : m_database(database) {}
    bool isOpen() const { return m_database.isOpen(); }

    // 群列表资料：登录后从服务端拉取，供 chatitem/群标题本地渲染
    bool upsertGroups(const QList<Protocol::GroupInfo> &groups);

    bool groupInfo(qint64 group_id, Protocol::GroupInfo &out) const;

    bool updateGroupInfo(qint64 group_id, const QString &name, qint64 owner_id,
                         int member_count, int profile_version, const QString &avatar);

    QString groupRemark(qint64 group_id) const;

    bool setGroupRemark(qint64 group_id, const QString &remark);

    // 群成员资料本地缓存：整群快照按 version 覆盖，退群成员保留 active=0 供历史消息渲染
    bool saveSnapshot(const Protocol::GroupInfo &info, const QList<Protocol::GroupMemberInfo> &members);
    bool replaceGroupProfiles(qint64 group_id, int version,
                              const QList<Protocol::GroupMemberInfo> &members);

    bool groupMemberProfile(qint64 group_id, qint64 user_id,
                            Protocol::GroupMemberInfo &out) const;

    int groupProfileVersion(qint64 group_id) const;

private:
    static bool writeGroups(QSqlDatabase &db, const QList<Protocol::GroupInfo> &groups);
    bool replaceSnapshot(qint64 group_id, int version, const QList<Protocol::GroupMemberInfo> &members,
                         const Protocol::GroupInfo *info);
    const LocalDatabase &m_database;
};
