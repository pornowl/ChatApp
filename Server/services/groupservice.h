#pragma once

#include "sessiongateway.h"
#include "requestmemo.h"

class GroupService
{
public:
    explicit GroupService(SessionGateway &gateway) : m_gateway(gateway) {}
    void prune(qint64 now) { pruneMemos(m_group_request_memos, now); }
    void pushGroupMemberList(qint64 group_id);
    void pushGroupListToMembers(qint64 group_id);
    void handleGroupChatMsg(QTcpSocket *sc, const Protocol::MessageData &msg);
    void handleGroupMemberListMsg(QTcpSocket *sc, const Protocol::MessageData &msg);
    void deliverOfflineGroupMessages(QTcpSocket *sc, qint64 user_id);
    void handleGroupCreateMsg(QTcpSocket *sc, const Protocol::MessageData &msg);
    void handleGroupRequestListMsg(QTcpSocket *sc, const Protocol::MessageData &msg);
    void handleGroupRequestReplyMsg(QTcpSocket *sc, const Protocol::MessageData &msg);
    void handleGroupNicknameSetMsg(QTcpSocket *sc, const Protocol::MessageData &msg);
    void handleGroupRenameMsg(QTcpSocket *sc, const Protocol::MessageData &msg);
    void handleGroupInviteMsg(QTcpSocket *sc, const Protocol::MessageData &msg);
    void deliverPendingGroupRequests(QTcpSocket *sc, qint64 user_id);
    void handleGroupRemoveMemberMsg(QTcpSocket *sc, const Protocol::MessageData &msg);
    void handleGroupLeaveMsg(QTcpSocket *sc, const Protocol::MessageData &msg);
    void handleGroupTransferOwnerMsg(QTcpSocket *sc, const Protocol::MessageData &msg);
    void handleGroupDissolveMsg(QTcpSocket *sc, const Protocol::MessageData &msg);
    void handleGroupListMsg(QTcpSocket *sc, const Protocol::MessageData &) { sendGroupList(sc); }

private:
    bool buildGroupMemberList(qint64 group_id, Protocol::GroupMemberListResult &res);
    void sendGroupMemberList(QTcpSocket *sc, qint64 group_id);
    void sendGroupListResult(QTcpSocket *sc, const Protocol::GroupListResponse &list);
    void pushGroupRename(qint64 group_id, const QString &name, const QString &avatar);
    void sendGroupList(QTcpSocket *sc);
    void handleGroupSearchMsg(QTcpSocket *sc, const Protocol::MessageData &msg);
    void handleGroupJoinMsg(QTcpSocket *sc, const Protocol::MessageData &msg);
    void sendGroupRequestList(QTcpSocket *sc, qint64 user_id,
                              const QString &request_id = QString());

    SessionGateway &m_gateway;
    QHash<QString, RequestMemo> m_group_request_memos;
};
