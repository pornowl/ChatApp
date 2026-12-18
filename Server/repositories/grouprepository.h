#pragma once

#include "protocol.h"
#include <optional>

namespace GroupRepository {
struct Summary {
    QString name;
    qint64 ownerId;
    QString avatar;
};

enum class ReplyResult { Applied, AlreadyHandled, Failed };

bool isGroupMember(qint64 group_id, qint64 user_id);
qint64 groupOwnerId(qint64 group_id);
int groupMemberCount(qint64 group_id);
QString groupNickname(qint64 group_id, qint64 user_id);
bool buildGroupMemberList(qint64 group_id, Protocol::GroupMemberListResult &res);
QList<qint64> groupMemberIds(qint64 group_id, bool *ok = nullptr);
void bumpGroupProfileVersion(qint64 group_id);
QHash<qint64, Protocol::GroupListResponse> buildGroupLists(const QList<qint64> &user_ids);
QList<qint64> groupsForUser(qint64 userId);
std::optional<Summary> summary(qint64 groupId);
// 查询失败返回 nullopt，群号不存在时 found 为 false。
std::optional<Protocol::GroupSearchResult> search(qint64 groupId, qint64 userId, qint64 *owner = nullptr);
bool create(qint64 groupId, const QString &name, const QString &avatar, qint64 owner, qint64 now);
bool hasPendingRequest(qint64 groupId, qint64 userId);
bool createRequest(qint64 groupId, qint64 userId, const QString &message, qint64 now);
QList<Protocol::GroupRequestPush> pendingRequests(qint64 user_id, bool *ok = nullptr);
ReplyResult reply(qint64 groupId, qint64 userId, bool accept, qint64 now);
bool invite(qint64 groupId, qint64 userId, qint64 now);
bool nicknameTaken(qint64 groupId, qint64 userId, const QString &nickname);
bool setNickname(qint64 groupId, qint64 userId, const QString &nickname, qint64 now);
bool rename(qint64 groupId, const QString &name, const QString &avatar);
bool removeMember(qint64 groupId, qint64 userId);
bool transferOwner(qint64 groupId, qint64 owner, qint64 successor);
bool dissolve(qint64 groupId, QList<qint64> *pendingApplicants = nullptr);
}
