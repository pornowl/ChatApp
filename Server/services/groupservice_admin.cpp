// 群管理：创建/搜索/申请/审批、邀请、改名、群昵称设置。
#include "groupservice.h"
#include "messagewriteerror.h"
#include "repositories/grouprepository.h"
#include "repositories/userrepository.h"
#include "repositories/friendrepository.h"
#include "group_rules.h"
#include "logger.h"
#include "servermetrics.h"

#include <QDateTime>
#include <QRandomGenerator>

void GroupService::handleGroupCreateMsg(QTcpSocket *sc, const Protocol::MessageData &msg)
{
    auto req = Protocol::GroupCreateRequest::fromJson(msg.data);
    const ClientInfo &me = m_gateway.session(sc);
    Protocol::GroupCreateResult res;

    const QString name = req ? req->name.trimmed() : QString();
    const QString avatar = req ? req->avatar : QString();

    if (me.m_user_id <= 0)
    {
        res.ok = false;
        res.err = QStringLiteral("未登录");
    }
    else if (name.isEmpty())
    {
        res.ok = false;
        res.err = QStringLiteral("群名称不能为空");
    }
    else if (name.size() > 20)
    {
        res.ok = false;
        res.err = QStringLiteral("群名称最多 20 个字");
    }
    else if (avatar.isEmpty())
    {
        res.ok = false;
        res.err = QStringLiteral("请选择群头像");
    }
    else if (avatar.size() > 512 * 1024)
    {
        res.ok = false;
        res.err = QStringLiteral("群头像数据过大");
    }
    else
    {
        // 随机 6 位群号，冲突就重试
        qint64 group_id = 0;
        for (int attempt = 0; attempt < 10 && group_id == 0; ++attempt)
        {
            const qint64 candidate = QRandomGenerator::global()->bounded(100000, 1000000);

            if (GroupRepository::create(candidate, name, avatar, me.m_user_id,
                                        QDateTime::currentMSecsSinceEpoch()))
                group_id = candidate;
        }

        if (group_id == 0)
        {
            res.ok = false;
            res.err = QStringLiteral("群号生成失败，请重试");
        }
        else
        {
            res.ok = true;
            res.group_id = group_id;
            res.name = name;
            res.avatar = avatar;
        }
    }

    Protocol::MessageData out;
    out.type = Protocol::MessageType::Group_create_result;
    out.request_id = msg.request_id;
    out.data = res.toJson();
    m_gateway.sendMessage(sc, out);
}

void GroupService::handleGroupSearchMsg(QTcpSocket *sc, const Protocol::MessageData &msg)
{
    auto req = Protocol::GroupSearchRequest::fromJson(msg.data);
    const qint64 me = m_gateway.session(sc).m_user_id;
    Protocol::GroupSearchResult res;

    if (req && me > 0)
    {
        if (auto group = GroupRepository::summary(req->group_id))
        {
            res.found = true;
            res.group_id = req->group_id;
            res.name = group->name;
            res.member_count = GroupRepository::groupMemberCount(req->group_id);
            res.joined = GroupRepository::isGroupMember(req->group_id, me);

            res.requested = GroupRepository::hasPendingRequest(req->group_id, me);
        }
    }

    Protocol::MessageData out;
    out.type = Protocol::MessageType::Group_search_result;
    out.request_id = msg.request_id;
    out.data = res.toJson();
    m_gateway.sendMessage(sc, out);
}

void GroupService::handleGroupJoinMsg(QTcpSocket *sc, const Protocol::MessageData &msg)
{
    auto req = Protocol::GroupJoinRequest::fromJson(msg.data);
    const ClientInfo &me = m_gateway.session(sc);
    Protocol::OperationResult res;

    if (!req || me.m_user_id <= 0)
    {
        res.ok = false;
        res.message = QStringLiteral("请求格式非法");
    }
    else
    {
        const auto group = GroupRepository::summary(req->group_id);
        if (!group)
        {
            res.ok = false;
            res.message = QStringLiteral("群号不存在");
        }
        else if (GroupRepository::isGroupMember(req->group_id, me.m_user_id))
        {
            res.ok = false;
            res.message = QStringLiteral("你已经在群里了");
        }
        else if (GroupRepository::groupMemberCount(req->group_id) >= GroupRules::kMemberLimit)
        {
            res.ok = false;
            res.message = QStringLiteral("群成员已达 %1 人上限").arg(GroupRules::kMemberLimit);
        }
        else
        {
            const QString group_name = group->name;
            if (GroupRepository::hasPendingRequest(req->group_id, me.m_user_id))
            {
                res.ok = false;
                res.message = QStringLiteral("已提交过申请，等待群主处理");
            }
            else
            {
                const qint64 now = QDateTime::currentMSecsSinceEpoch();
                if (!GroupRepository::createRequest(req->group_id, me.m_user_id, req->message, now))
                {
                    res.ok = false;
                    res.message = QStringLiteral("服务端保存申请失败");
                }
                else
                {
                    res.ok = true;
                    res.message = QStringLiteral("申请已提交，等待群主同意");

                    // 只推给群主
                    const qint64 owner = group->ownerId;
                    if (QTcpSocket *owner_sc = m_gateway.findSocketByUserId(owner))
                    {
                        Protocol::GroupRequestPush push;
                        push.group_id      = req->group_id;
                        push.group_name    = group_name;
                        push.from_id       = me.m_user_id;
                        push.from_account  = me.m_account;
                        push.from_nickname = me.m_nickname;
                        push.message       = req->message;
                        push.ts            = now;

                        Protocol::MessageData out;
                        out.type = Protocol::MessageType::Group_request_push;
                        out.data = push.toJson();
                        m_gateway.sendMessage(owner_sc, out);
                    }
                }
            }
        }
    }

    Protocol::MessageData out;
    out.type = Protocol::MessageType::Operation_result;
    out.request_id = msg.request_id;
    out.data = res.toJson();
    m_gateway.sendMessage(sc, out);
}

void GroupService::sendGroupRequestList(QTcpSocket *sc, qint64 user_id,
                                      const QString &request_id)
{
    Protocol::GroupRequestList list;

    if (user_id <= 0)
        return;
    bool ok = false;
    list.requests = GroupRepository::pendingRequests(user_id, &ok);
    if (!ok)
        return reportOperationError(m_gateway, sc, request_id, QStringLiteral("入群申请读取失败，请稍后刷新"));

    Protocol::MessageData out;
    out.type = Protocol::MessageType::Group_request_list_result;
    out.request_id = request_id;
    out.data = list.toJson();
    m_gateway.sendMessage(sc, out);
}

void GroupService::handleGroupRequestListMsg(QTcpSocket *sc, const Protocol::MessageData &msg)
{
    sendGroupRequestList(sc, m_gateway.session(sc).m_user_id, msg.request_id);
}

void GroupService::handleGroupRequestReplyMsg(QTcpSocket *sc, const Protocol::MessageData &msg)
{
    auto reply = Protocol::GroupRequestReply::fromJson(msg.data);
    const ClientInfo &me = m_gateway.session(sc);
    if (!reply || me.m_user_id <= 0)
        return;

    // 只有群主能处理
    if (GroupRepository::groupOwnerId(reply->group_id) != me.m_user_id)
    {
        LOG_DEBUG() << "非群主尝试处理入群申请:" << me.m_user_id << "group" << reply->group_id;
        return;
    }

    if (reply->accept && GroupRepository::groupMemberCount(reply->group_id) >= GroupRules::kMemberLimit)
    {
        Protocol::OperationResult result;
        result.ok = false;
        result.message = QStringLiteral("群成员已达 %1 人上限，无法同意该申请")
                             .arg(GroupRules::kMemberLimit);

        Protocol::MessageData out;
        out.type = Protocol::MessageType::Operation_result;
        out.request_id = msg.request_id;
        out.data = result.toJson();
        m_gateway.sendMessage(sc, out);

        sendGroupRequestList(sc, me.m_user_id);
        return;
    }

    const auto result = GroupRepository::reply(reply->group_id, reply->from_id, reply->accept,
                                               QDateTime::currentMSecsSinceEpoch());
    if (result == GroupRepository::ReplyResult::Failed)
    {
        const auto owner = me.m_user_id;
        reportOperationError(m_gateway, sc, msg.request_id, QStringLiteral("入群申请处理失败，请稍后重试"));
        if (m_gateway.connected(sc))
            sendGroupRequestList(sc, owner);
        return;
    }
    if (result == GroupRepository::ReplyResult::AlreadyHandled)
    {
        // 已被其他请求处理过，刷新一下列表即可
        sendGroupRequestList(sc, me.m_user_id);
        return;
    }

    if (reply->accept)
    {
        // 成员数 / 成员资料都变了：版本递增后推群列表和成员快照
        GroupRepository::bumpGroupProfileVersion(reply->group_id);
        pushGroupListToMembers(reply->group_id);
        pushGroupMemberList(reply->group_id);
    }

    // 通知申请人结果
    if (QTcpSocket *applicant = m_gateway.findSocketByUserId(reply->from_id))
    {
        Protocol::OperationResult res;
        res.ok = reply->accept;
        res.message = reply->accept ? QStringLiteral("群主同意你加入群聊")
                                    : QStringLiteral("群主拒绝了你的入群申请");

        Protocol::MessageData out;
        out.type = Protocol::MessageType::Operation_result;
        out.data = res.toJson();
        m_gateway.sendMessage(applicant, out);
    }

    // 群主客户端会先乐观移除申请项；以服务端最新列表为准刷新一次，
    // 容量不足等失败情况下也能把申请项恢复回来。
    sendGroupRequestList(sc, me.m_user_id);
}
void GroupService::handleGroupNicknameSetMsg(QTcpSocket *sc, const Protocol::MessageData &msg)
{
    auto req = Protocol::GroupNicknameSetRequest::fromJson(msg.data);
    const ClientInfo &me = m_gateway.session(sc);

    Protocol::GroupNicknameResult res;
    res.group_id = req ? req->group_id : 0;

    const QString nickname = req ? req->nickname.trimmed() : QString();

    if (!req || me.m_user_id <= 0)
    {
        res.ok = false;
        res.err = QStringLiteral("请求格式非法");
    }
    else if (!GroupRepository::isGroupMember(req->group_id, me.m_user_id))
    {
        res.ok = false;
        res.err = QStringLiteral("你不在这个群里");
    }
    else if (nickname.isEmpty())
    {
        res.ok = false;
        res.err = QStringLiteral("群昵称不能为空");
    }
    else if (nickname.size() > 20)
    {
        res.ok = false;
        res.err = QStringLiteral("群昵称最多 20 个字");
    }
    else
    {
        // 群内不能重名：拿"其他成员当前显示名"（自定义优先，否则账号昵称）比，忽略大小写
        if (GroupRepository::nicknameTaken(req->group_id, me.m_user_id, nickname))
        {
            res.ok = false;
            res.err = QStringLiteral("这个群昵称已经被其他成员用了");
        }
        else
        {
            if (!GroupRepository::setNickname(req->group_id, me.m_user_id, nickname,
                                              QDateTime::currentMSecsSinceEpoch()))
            {
                res.ok = false;
                res.err = QStringLiteral("服务端保存失败，请重试");
            }
            else
            {
                res.ok = true;
                res.nickname = nickname;
            }
        }
    }

    Protocol::MessageData out;
    out.type = Protocol::MessageType::Group_nickname_result;
    out.request_id = msg.request_id;
    out.data = res.toJson();
    m_gateway.sendMessage(sc, out);

    // 改完给全体在线成员广播新成员列表（其他开着详情页的人也能看到）
    if (res.ok)
    {
        GroupRepository::bumpGroupProfileVersion(res.group_id);
        pushGroupMemberList(res.group_id);
    }
}

void GroupService::handleGroupRenameMsg(QTcpSocket *sc, const Protocol::MessageData &msg)
{
    auto req = Protocol::GroupRenameRequest::fromJson(msg.data);
    const ClientInfo &me = m_gateway.session(sc);

    const QString name = req ? req->name.trimmed() : QString();

    Protocol::GroupRenameResult res;
    res.group_id = req ? req->group_id : 0;

    const auto group = req ? GroupRepository::summary(req->group_id) : std::nullopt;
    const QString current_avatar = group ? group->avatar : QString();
    const QString avatar = req && !req->avatar.isEmpty() ? req->avatar : current_avatar;

    if (!req || me.m_user_id <= 0)
    {
        res.ok = false;
        res.err = QStringLiteral("请求格式非法");
    }
    else if (!group)
    {
        res.ok = false;
        res.err = QStringLiteral("群不存在");
    }
    else if (group->ownerId != me.m_user_id)
    {
        res.ok = false;
        res.err = QStringLiteral("只有群主可以修改群资料");
    }
    else if (name.isEmpty())
    {
        res.ok = false;
        res.err = QStringLiteral("群名称不能为空");
    }
    else if (name.size() > 20)
    {
        res.ok = false;
        res.err = QStringLiteral("群名称最多 20 个字");
    }
    else if (avatar.size() > 512 * 1024)
    {
        res.ok = false;
        res.err = QStringLiteral("群头像数据过大");
    }
    else
    {
        if (!GroupRepository::rename(req->group_id, name, avatar))
        {
            res.ok = false;
            res.err = QStringLiteral("服务端保存失败，请重试");
        }
        else
        {
            res.ok = true;
            res.name = name;
            res.avatar = avatar;
        }
    }

    if (res.ok)
    {
        // 所有人都要同步：详情页标题、会话标题、群列表、群头像
        pushGroupRename(res.group_id, res.name, res.avatar);
        pushGroupListToMembers(res.group_id);
    }
    else
    {
        Protocol::MessageData out;
        out.type = Protocol::MessageType::Group_rename_result;
        out.request_id = msg.request_id;
        out.data = res.toJson();
        m_gateway.sendMessage(sc, out);
    }
}

void GroupService::handleGroupInviteMsg(QTcpSocket *sc, const Protocol::MessageData &msg)
{
    auto req = Protocol::GroupInviteRequest::fromJson(msg.data);
    const ClientInfo &me = m_gateway.session(sc);

    Protocol::GroupInviteResult res;
    res.group_id = req ? req->group_id : 0;
    res.to_id = req ? req->to_id : 0;

    if (!req || me.m_user_id <= 0)
    {
        res.ok = false;
        res.message = QStringLiteral("请求格式非法");
    }
    else if (req->to_id == me.m_user_id)
    {
        res.ok = false;
        res.message = QStringLiteral("不能邀请自己");
    }
    else if (!GroupRepository::isGroupMember(req->group_id, me.m_user_id))
    {
        res.ok = false;
        res.message = QStringLiteral("你不在这个群里");
    }
    else
    {
        const auto group = GroupRepository::summary(req->group_id);
        const auto target = UserRepository::profile(req->to_id);
        if (!group)
        {
            res.ok = false;
            res.message = QStringLiteral("群不存在");
        }
        else if (!target)
        {
            res.ok = false;
            res.message = QStringLiteral("找不到这个用户");
        }
        else if (GroupRepository::isGroupMember(req->group_id, req->to_id))
        {
            res.ok = false;
            res.message = QStringLiteral("TA 已经在群里了");
        }
        else if (GroupRepository::groupMemberCount(req->group_id) >= GroupRules::kMemberLimit)
        {
            res.ok = false;
            res.message = QStringLiteral("群成员已达 %1 人上限").arg(GroupRules::kMemberLimit);
        }
        else
        {
            // 只能邀请自己的好友
            if (!FriendRepository::areFriends(me.m_user_id, req->to_id))
            {
                res.ok = false;
                res.message = QStringLiteral("只能邀请自己的好友");
            }
            else
            {
                if (GroupRepository::hasPendingRequest(req->group_id, req->to_id))
                {
                    res.ok = false;
                    res.message = QStringLiteral("已经邀请过 TA 了，等待群主处理");
                }
                else
                {
                    const QString group_name = group->name;
                    const qint64 owner = group->ownerId;

                    if (owner == me.m_user_id)
                    {
                        // 群主邀请：直接入群，进群前的历史不补
                        if (!GroupRepository::invite(req->group_id, req->to_id,
                                                     QDateTime::currentMSecsSinceEpoch()))
                        {
                            res.ok = false;
                            res.message = QStringLiteral("服务端保存失败，请重试");
                        }
                        else
                        {
                            res.ok = true;
                            res.added = true;
                            res.message = QStringLiteral("已将 %1 加入群聊")
                                              .arg(GroupRepository::groupNickname(req->group_id, req->to_id));

                            GroupRepository::bumpGroupProfileVersion(req->group_id);
                            pushGroupListToMembers(req->group_id);
                            pushGroupMemberList(req->group_id);
                        }
                    }
                    else
                    {
                        const QString inviter = me.m_nickname.isEmpty() ? me.m_account : me.m_nickname;
                        const QString message = QStringLiteral("由 %1 邀请加入").arg(inviter);

                        const qint64 now = QDateTime::currentMSecsSinceEpoch();
                        if (!GroupRepository::createRequest(req->group_id, req->to_id, message, now))
                        {
                            res.ok = false;
                            res.message = QStringLiteral("服务端保存申请失败");
                        }
                        else
                        {
                            res.ok = true;
                            res.message = QStringLiteral("邀请已发送，等待群主同意");

                            // 只推给群主：申请人（被邀请的好友）等信息照旧，附言里写清是谁邀请的
                            if (QTcpSocket *owner_sc = m_gateway.findSocketByUserId(owner))
                            {
                                Protocol::GroupRequestPush push;
                                push.group_id      = req->group_id;
                                push.group_name    = group_name;
                                push.from_id       = req->to_id;
                                push.from_account  = target->account;
                                push.from_nickname = target->nickname;
                                push.message       = message;
                                push.ts            = now;

                                Protocol::MessageData out;
                                out.type = Protocol::MessageType::Group_request_push;
                                out.data = push.toJson();
                                m_gateway.sendMessage(owner_sc, out);
                            }
                        }
                    }
                }
            }
        }
    }

    Protocol::MessageData out;
    out.type = Protocol::MessageType::Group_invite_result;
    out.request_id = msg.request_id;
    out.data = res.toJson();
    m_gateway.sendMessage(sc, out);
}

void GroupService::deliverPendingGroupRequests(QTcpSocket *sc, qint64 user_id)
{
    int count = 0;
    for (const auto &push : GroupRepository::pendingRequests(user_id))
    {
        Protocol::MessageData out;
        out.type = Protocol::MessageType::Group_request_push;
        out.data = push.toJson();
        m_gateway.sendMessage(sc, out);
        ++count;
    }

    if (count > 0)
        LOG_DEBUG() << "给 user_id=" << user_id << "补推了" << count << "条群申请";
}

void GroupService::handleGroupRemoveMemberMsg(QTcpSocket *sc, const Protocol::MessageData &msg)
{
    auto req = Protocol::GroupRemoveMemberRequest::fromJson(msg.data);
    const ClientInfo &me = m_gateway.session(sc);

    Protocol::GroupRemoveMemberResult res;
    res.group_id = req ? req->group_id : 0;
    res.to_id = req ? req->to_id : 0;

    if (!req || me.m_user_id <= 0)
    {
        res.err = QStringLiteral("请求格式非法");
    }
    else if (GroupRepository::groupOwnerId(req->group_id) != me.m_user_id)
    {
        res.err = QStringLiteral("只有群主可以移出群成员");
    }
    else if (req->to_id <= 0 || req->to_id == me.m_user_id)
    {
        res.err = QStringLiteral("不能移出自己");
    }
    else if (!GroupRepository::isGroupMember(req->group_id, req->to_id))
    {
        res.err = QStringLiteral("该成员不在群里");
    }
    else
    {
        const auto group = GroupRepository::summary(req->group_id);
        const QString group_name = group ? group->name : QString();
        if (GroupRepository::removeMember(req->group_id, req->to_id))
        {
            res.ok = true;
            GroupRepository::bumpGroupProfileVersion(req->group_id);
            pushGroupListToMembers(req->group_id);
            pushGroupMemberList(req->group_id);

            if (QTcpSocket *removed = m_gateway.findSocketByUserId(req->to_id))
                sendGroupList(removed);
        }
        else
        {
            res.err = QStringLiteral("移出成员失败，请稍后重试");
        }
    }

    Protocol::MessageData out;
    out.type = Protocol::MessageType::Group_remove_member_result;
    out.request_id = msg.request_id;
    out.data = res.toJson();
    m_gateway.sendMessage(sc, out);
}

void GroupService::handleGroupLeaveMsg(QTcpSocket *sc, const Protocol::MessageData &msg)
{
    auto req = Protocol::GroupLeaveRequest::fromJson(msg.data);
    const ClientInfo &me = m_gateway.session(sc);

    Protocol::GroupLeaveResult res;
    res.group_id = req ? req->group_id : 0;

    if (!req)
    {
        res.err = QStringLiteral("请求格式错误");
    }
    else if (me.m_user_id <= 0)
    {
        res.err = QStringLiteral("未登录");
    }
    else if (!GroupRepository::isGroupMember(req->group_id, me.m_user_id))
    {
        res.err = QStringLiteral("你不在这个群里");
    }
    else if (GroupRepository::groupOwnerId(req->group_id) == me.m_user_id)
    {
        // 群主必须先把群主转给别人，或直接解散群聊。
        res.err = QStringLiteral("群主不能直接退出群聊，请先转移群主或解散群聊");
    }
    else
    {
        SqlScope sql_scope(QStringLiteral("group.leave"));
        if (GroupRepository::removeMember(req->group_id, me.m_user_id))
        {
            GroupRepository::bumpGroupProfileVersion(req->group_id);
            pushGroupMemberList(req->group_id);
            pushGroupListToMembers(req->group_id);
            res.ok = true;
        }
        else
        {
            res.err = QStringLiteral("退出群聊失败，请稍后重试");
        }
    }

    Protocol::MessageData out;
    out.type = Protocol::MessageType::Group_leave_result;
    out.request_id = msg.request_id;
    out.data = res.toJson();
    m_gateway.sendMessage(sc, out);
}

void GroupService::handleGroupTransferOwnerMsg(QTcpSocket *sc, const Protocol::MessageData &msg)
{
    auto req = Protocol::GroupTransferOwnerRequest::fromJson(msg.data);
    const ClientInfo &me = m_gateway.session(sc);

    Protocol::GroupTransferOwnerResult res;
    res.group_id = req ? req->group_id : 0;
    res.to_id = req ? req->to_id : 0;

    if (!req || me.m_user_id <= 0)
    {
        res.err = QStringLiteral("请求格式非法");
    }
    else if (req->to_id <= 0 || req->to_id == me.m_user_id)
    {
        res.err = QStringLiteral("不能把群主转移给自己");
    }
    else if (GroupRepository::groupOwnerId(req->group_id) <= 0)
    {
        res.err = QStringLiteral("群不存在");
    }
    else if (GroupRepository::groupOwnerId(req->group_id) != me.m_user_id)
    {
        res.err = QStringLiteral("只有群主可以转移群主");
    }
    else if (!GroupRepository::isGroupMember(req->group_id, req->to_id))
    {
        res.err = QStringLiteral("对方不在群里");
    }
    else
    {
        SqlScope sql_scope(QStringLiteral("group.transfer_owner"));

        if (!GroupRepository::transferOwner(req->group_id, me.m_user_id, req->to_id))
        {
            res.err = QStringLiteral("转移群主失败，请稍后重试");
        }
        else
        {
            res.ok = true;
            GroupRepository::bumpGroupProfileVersion(req->group_id);
            // 先推成员快照（新群主排第一）和群列表（owner_id 同步），再回执结果。
            pushGroupMemberList(req->group_id);
            pushGroupListToMembers(req->group_id);

            // 待处理的入群申请归新群主处理：老群主清掉旧列表，新群主拿到最新列表。
            sendGroupRequestList(sc, me.m_user_id);
            if (QTcpSocket *new_owner_sc = m_gateway.findSocketByUserId(req->to_id))
                sendGroupRequestList(new_owner_sc, req->to_id);
        }
    }

    Protocol::MessageData out;
    out.type = Protocol::MessageType::Group_transfer_owner_result;
    out.request_id = msg.request_id;
    out.data = res.toJson();
    m_gateway.sendMessage(sc, out);
}

void GroupService::handleGroupDissolveMsg(QTcpSocket *sc, const Protocol::MessageData &msg)
{
    auto req = Protocol::GroupDissolveRequest::fromJson(msg.data);
    const ClientInfo &me = m_gateway.session(sc);

    Protocol::GroupDissolveResult res;
    res.group_id = req ? req->group_id : 0;

    if (!req || me.m_user_id <= 0)
    {
        res.err = QStringLiteral("请求格式非法");
    }
    else if (GroupRepository::groupOwnerId(req->group_id) <= 0)
    {
        res.err = QStringLiteral("群不存在");
    }
    else if (GroupRepository::groupOwnerId(req->group_id) != me.m_user_id)
    {
        res.err = QStringLiteral("只有群主可以解散群聊");
    }
    else
    {
        SqlScope sql_scope(QStringLiteral("group.dissolve"));

        const QList<qint64> member_ids = GroupRepository::groupMemberIds(req->group_id);
        if (!GroupRepository::dissolve(req->group_id))
        {
            res.err = QStringLiteral("解散群聊失败，请稍后重试");
        }
        else
        {
            res.ok = true;

            // 给所有原成员推最新群列表，再广播解散结果；成功后不再单独回执。
            const QHash<qint64, Protocol::GroupListResponse> lists = GroupRepository::buildGroupLists(member_ids);
            Protocol::MessageData dmsg;
            dmsg.type = Protocol::MessageType::Group_dissolve_result;
            dmsg.data = res.toJson();
            const QByteArray frame = Protocol::pack(dmsg);

            for (qint64 id : member_ids)
            {
                if (QTcpSocket *member_sc = m_gateway.findSocketByUserId(id))
                {
                    if (lists.contains(id))
                        sendGroupListResult(member_sc, lists.value(id));
                    m_gateway.sendFrame(member_sc, frame);
                }
            }
            return;
        }
    }

    Protocol::MessageData out;
    out.type = Protocol::MessageType::Group_dissolve_result;
    out.request_id = msg.request_id;
    out.data = res.toJson();
    m_gateway.sendMessage(sc, out);
}
