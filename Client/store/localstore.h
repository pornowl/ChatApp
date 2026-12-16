#pragma once

#include "messagerepository.h"
#include "conversationrepository.h"
#include "friendrepository.h"
#include "grouprepository.h"

// 每个窗口持有一份存储。切换账号时仅替换连接，仓储引用保持有效。
class LocalStore
{
private:
    LocalDatabase m_database;

public:
    MessageRepository messageRepo{m_database};
    ConversationRepository conversationRepo{m_database};
    FriendRepository friendRepo{m_database};
    GroupRepository groupRepo{m_database};

    bool open(qint64 uid);
    void close() { m_database.close(); }
    bool isOpen() const { return m_database.isOpen(); }

    // 客户端数据目录下的 Download 文件夹；下载文件统一保存在这里。
    // 文件名带 file_id 前缀，避免同名文件互相覆盖，也方便重新登录时校验。
    static QString downloadDirectory();
    static QString downloadFilePath(const QString &file_id, const QString &file_name);

    // 账号目录下的 account.json：个人资料快照
    static bool saveAccountInfo(qint64 uid, const QString &account, const QString &nickname,
                                const QString &avatar, const QString &signature = QString());

    // 兼容原有调用者。新业务通过上方各仓储访问数据。
    bool saveMessage(int peer_type, qint64 peer_id, bool is_self,
                     const QString &body, qint64 ts, qint64 server_id = 0,
                     const QString &sender_name = QString(), int kind = 0,
                     int state = 0, qint64 sender_id = 0,
                     const QString &sender_avatar = QString())
    {
        return messageRepo.saveMessage(peer_type, peer_id, is_self, body, ts, server_id,
                                       sender_name, kind, state, sender_id, sender_avatar);
    }

    bool saveOutgoing(int peer_type, qint64 peer_id, const QString &body,
                      qint64 ts, const QString &request_id, int state = 0, int kind = 0)
    {
        return messageRepo.saveOutgoing(peer_type, peer_id, body, ts, request_id, state, kind);
    }

    bool markSent(const QString &request_id, qint64 server_id, qint64 ts)
    {
        return messageRepo.markSent(request_id, server_id, ts);
    }

    bool markFileDownloaded(const QString &file_id, const QString &file_path)
    {
        return messageRepo.markFileDownloaded(file_id, file_path);
    }

    bool clearFileDownloaded(const QString &file_id)
    {
        return messageRepo.clearFileDownloaded(file_id);
    }

    bool markFailed(const QString &request_id)
    {
        return messageRepo.markFailed(request_id);
    }

    bool upsertUserProfiles(const QList<Protocol::FriendInfo> &friends)
    {
        return friendRepo.upsertUserProfiles(friends);
    }

    bool userProfile(qint64 uid, Protocol::FriendInfo &out) const
    {
        return friendRepo.userProfile(uid, out);
    }

    bool updateFriendSettings(qint64 uid, const QString &remark, bool muted, bool blocked)
    {
        return friendRepo.updateFriendSettings(uid, remark, muted, blocked);
    }

    bool upsertGroups(const QList<Protocol::GroupInfo> &groups)
    {
        return groupRepo.upsertGroups(groups);
    }

    bool groupInfo(qint64 group_id, Protocol::GroupInfo &out) const
    {
        return groupRepo.groupInfo(group_id, out);
    }

    bool updateGroupInfo(qint64 group_id, const QString &name, qint64 owner_id,
                         int member_count, int profile_version, const QString &avatar)
    {
        return groupRepo.updateGroupInfo(group_id, name, owner_id, member_count, profile_version, avatar);
    }

    QString groupRemark(qint64 group_id) const
    {
        return groupRepo.groupRemark(group_id);
    }

    bool setGroupRemark(qint64 group_id, const QString &remark)
    {
        return groupRepo.setGroupRemark(group_id, remark);
    }

    bool replaceGroupProfiles(qint64 group_id, int version,
                              const QList<Protocol::GroupMemberInfo> &members)
    {
        return groupRepo.replaceGroupProfiles(group_id, version, members);
    }

    bool groupMemberProfile(qint64 group_id, qint64 user_id,
                            Protocol::GroupMemberInfo &out) const
    {
        return groupRepo.groupMemberProfile(group_id, user_id, out);
    }

    int groupProfileVersion(qint64 group_id) const
    {
        return groupRepo.groupProfileVersion(group_id);
    }

    bool setState(int peer_type, qint64 server_id, int state)
    {
        return messageRepo.setState(peer_type, server_id, state);
    }

    bool hasServerMessage(int peer_type, qint64 server_id) const
    {
        return messageRepo.hasServerMessage(peer_type, server_id);
    }

    bool deleteConversation(int peer_type, qint64 peer_id)
    {
        return conversationRepo.deleteConversation(peer_type, peer_id);
    }

    QList<LocalMessage> messages(int peer_type, qint64 peer_id, int limit = 200) const
    {
        return messageRepo.messages(peer_type, peer_id, limit);
    }

    QList<LocalSearchResult> searchMessages(const QString &keyword, int limit = 100) const
    {
        return messageRepo.searchMessages(keyword, limit);
    }

    QList<LocalMessage> messagesAround(int peer_type, qint64 peer_id,
                                       qint64 focus_local_id, int limit = 200) const
    {
        return messageRepo.messagesAround(peer_type, peer_id, focus_local_id, limit);
    }

    QList<LocalConversation> conversations() const
    {
        return conversationRepo.conversations();
    }

    bool upsertConversation(int peer_type, qint64 peer_id, const QString &name)
    {
        return conversationRepo.upsertConversation(peer_type, peer_id, name);
    }
};
