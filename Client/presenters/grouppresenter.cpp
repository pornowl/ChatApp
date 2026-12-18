#include "grouppresenter.h"
#include "group_rules.h"

#include <utility>

using Protocol::MessageType;

static QString groupRequestKey(qint64 group_id, qint64 from_id)
{
    return QStringLiteral("%1|%2").arg(group_id).arg(from_id);
}

GroupPresenter::GroupPresenter(LocalStore &store, qint64 uid, RequestSender send)
    : m_groupRepo(store.groupRepo), m_uid(uid), m_send(std::move(send))
{
    m_inviteTimer.setSingleShot(true);
    connect(&m_inviteTimer, &QTimer::timeout, this, [this] {
        m_errors.append(tr("部分邀请未收到回执"));
        finishInvites();
    });
}

QString GroupPresenter::name(qint64 id, const QString &fallback) const
{
    const auto value = info(id).name;
    return value.isEmpty() ? fallback : value;
}

QString GroupPresenter::displayName(qint64 id) const
{
    return remark(id).isEmpty() ? name(id) : remark(id);
}

QString GroupPresenter::nickname(qint64 id, const QString &fallback) const
{
    return m_nicknames.value(id, fallback);
}

void GroupPresenter::refresh(bool reconnect)
{
    if (reconnect)
        m_synced = false;
    m_send(MessageType::Group_list, {});
}

void GroupPresenter::refreshRequests()
{
    m_send(MessageType::Group_request_list, {});
}

void GroupPresenter::reply(qint64 group, qint64 from, bool accept)
{
    Protocol::GroupRequestReply req{group, from, accept};
    if (!m_send(MessageType::Group_request_reply, req.toJson()).isEmpty())
    {
        m_requests.remove(groupRequestKey(group, from));
        emit changed();
    }
}

void GroupPresenter::requestProfile(qint64 id)
{
    if (id <= 0 || m_loading.contains(id))
        return;
    const auto request = m_send(MessageType::Group_member_list, Protocol::GroupMemberListRequest{id}.toJson());
    if (request.isEmpty())
        return;
    m_loading.insert(id, request);
    QTimer::singleShot(3000, this, [this, id, request] {
        if (m_loading.value(id) == request)
            m_loading.remove(id);
    });
}

void GroupPresenter::prepareConversation(qint64 id)
{
    Protocol::GroupMemberInfo self;
    if (m_groupRepo.groupMemberProfile(id, m_uid, self) && !self.group_nickname.isEmpty())
        m_nicknames[id] = self.group_nickname;
    const int local = m_groupRepo.groupProfileVersion(id);
    if (local <= 0 || local < info(id).profile_version)
        requestProfile(id);
}

void GroupPresenter::create(const QString &name, const QString &avatar)
{
    if (!name.isEmpty() && !avatar.isEmpty())
        m_send(MessageType::Group_create, Protocol::GroupCreateRequest{name, avatar}.toJson());
}

void GroupPresenter::rename(qint64 id, const QString &name, const QString &avatar)
{
    const QString title = name.trimmed();
    if (id <= 0 || title.isEmpty())
        return;
    if (m_send(MessageType::Group_rename, Protocol::GroupRenameRequest{id, title, avatar}.toJson()).isEmpty())
        emit status(id, tr("未连接服务器"), true);
    else
        emit status(id, tr("正在保存..."), false);
}

void GroupPresenter::leave(qint64 id)
{
    Protocol::GroupLeaveRequest req{id};
    if (m_send(MessageType::Group_leave, req.toJson()).isEmpty())
        emit status(id, tr("未连接服务器"), true);
}

void GroupPresenter::dissolve(qint64 id)
{
    Protocol::GroupDissolveRequest req{id};
    if (m_send(MessageType::Group_dissolve, req.toJson()).isEmpty())
        emit status(id, tr("未连接服务器"), true);
}

void GroupPresenter::transfer(qint64 id, qint64 member)
{
    Protocol::GroupTransferOwnerRequest req{id, member};
    if (m_send(MessageType::Group_transfer_owner, req.toJson()).isEmpty())
        emit status(id, tr("未连接服务器"), true);
}

void GroupPresenter::removeMember(qint64 id, qint64 member)
{
    Protocol::GroupRemoveMemberRequest req{id, member};
    if (m_send(MessageType::Group_remove_member, req.toJson()).isEmpty())
        emit status(id, tr("未连接服务器"), true);
}

bool GroupPresenter::setRemark(qint64 id, const QString &remark)
{
    const auto value = remark.trimmed();
    if (!m_groupRepo.setGroupRemark(id, value))
        return false;
    m_remarks[id] = value;
    emit infoChanged(id);
    emit changed();
    return true;
}

void GroupPresenter::setNickname(qint64 id, const QString &nickname, const QString &fallback,
                                 const QHash<qint64, Protocol::GroupMemberInfo> &members)
{
    const QString value = nickname.trimmed();
    if (value.isEmpty() || value.size() > 20)
        return emit nicknameError(id, value.isEmpty() ? tr("群昵称不能为空") : tr("群昵称最多 20 个字"));
    if (value == this->nickname(id, fallback))
        return emit nicknameSaved(id, value);
    for (const auto &m : members)
        if (m.user_id != m_uid && m.group_nickname.compare(value, Qt::CaseInsensitive) == 0)
            return emit nicknameError(id, tr("这个群昵称已经被其他成员用了"));
    Protocol::GroupNicknameSetRequest req{id, value};
    if (m_send(MessageType::Group_nickname_set, req.toJson()).isEmpty())
        return emit nicknameError(id, tr("未连接服务器，修改没有发出去"));
    emit nicknameSaving(id);
}

bool GroupPresenter::canInvite(qint64 id)
{
    if (id <= 0)
        return false;
    if (info(id).member_count >= GroupRules::kMemberLimit)
    {
        emit status(id, tr("群成员已达 %1 人上限").arg(GroupRules::kMemberLimit), true);
        return false;
    }
    if (inviting())
    {
        emit status(id, tr("上一批邀请还在处理中，请稍候"), false);
        return false;
    }
    return true;
}

void GroupPresenter::invite(qint64 id, const QList<qint64> &users, const QString &nickname)
{
    if (users.isEmpty() || !canInvite(id))
        return;
    m_inviteGroup = id;
    m_ok = m_added = 0;
    m_errors.clear();
    for (auto uid : users)
    {
        Protocol::GroupInviteRequest req{id, uid, tr("%1 邀请好友加入群聊").arg(nickname)};
        const auto request = m_send(MessageType::Group_invite, req.toJson());
        if (!request.isEmpty())
            m_invites.insert(request);
        else
            m_errors.append(tr("未连接服务器，邀请没有发出去"));
    }
    if (inviting())
        m_inviteTimer.start(30000);
    else
        finishInvites();
}

void GroupPresenter::finishInvites()
{
    m_inviteTimer.stop();
    m_invites.clear();
    QString summary;
    if (!m_errors.isEmpty())
        summary = m_ok ? tr("成功 %1 位，失败：%2").arg(m_ok).arg(m_errors.first()) : m_errors.first();
    else
        summary = m_added ? tr("已将 %1 位好友加入群聊").arg(m_added) : tr("邀请已发送，等待群主同意");
    emit status(m_inviteGroup, summary, !m_errors.isEmpty());
}

void GroupPresenter::clearMembership(qint64 id)
{
    // 退群和解散只清理通讯录，历史消息仍可打开。
    m_groups.remove(id);
    m_remarks.remove(id);
    m_nicknames.remove(id);
    m_loading.remove(id);
    m_order.removeAll(id);
    m_requests.removeIf([id](auto it) { return it.value().group_id == id; });
    if (id == m_inviteGroup)
    {
        m_inviteTimer.stop();
        m_invites.clear();
    }
}

void GroupPresenter::forget(qint64 id, bool dissolved)
{
    clearMembership(id);
    emit departed(id, dissolved);
    emit changed();
}

void GroupPresenter::handleMessage(const Protocol::MessageData &msg)
{
    switch (msg.type)
    {
    case MessageType::Group_create_result:
        if (const auto r = Protocol::GroupCreateResult::fromJson(msg.data))
        {
            if (r->ok)
            {
                auto &g = m_groups[r->group_id];
                g.group_id = r->group_id;
                g.name = r->name;
                g.avatar = r->avatar;
                refresh();
            }
            emit created(*r);
        }
        break;
    case MessageType::Group_request_push:
        if (const auto r = Protocol::GroupRequestPush::fromJson(msg.data))
        {
            m_requests.insert(groupRequestKey(r->group_id, r->from_id), *r);
            emit changed();
        }
        break;
    case MessageType::Group_request_list_result:
        if (const auto r = Protocol::GroupRequestList::fromJson(msg.data))
        {
            m_requests.clear();
            for (const auto &item : r->requests)
                m_requests.insert(groupRequestKey(item.group_id, item.from_id), item);
            emit changed();
        }
        break;
    case MessageType::Group_list_result:
        if (const auto r = Protocol::GroupListResponse::fromJson(msg.data))
        {
            const bool cached = m_groupRepo.upsertGroups(r->groups);
            if (!cached)
                emit storageError(tr("群列表已获取，本地缓存更新失败"));
            // 完整列表也涵盖被移出及离线期间解散的群。保留本地历史资料，
            // 但不能继续使用旧的成员身份。退群和解散提示仍由各自回执触发。
            QSet<qint64> previous(m_order.cbegin(), m_order.cend());
            m_order.clear();
            for (const auto &g : r->groups)
            {
                const auto id = g.group_id;
                previous.remove(id);
                m_order.append(id);
                m_groups[id] = g;
                if (cached)
                    m_remarks[id] = m_groupRepo.groupRemark(id);
                const int local = m_groupRepo.groupProfileVersion(id);
                if (!m_synced || local <= 0 || local < g.profile_version)
                    requestProfile(id);
            }
            for (const auto id : std::as_const(previous))
                clearMembership(id);
            m_synced = true;
            emit listReady(r->groups);
            emit changed();
        }
        break;
    case MessageType::Group_member_list_result:
        if (const auto r = Protocol::GroupMemberListResult::fromJson(msg.data))
        {
            const auto id = r->group_id;
            m_loading.remove(id);
            if (!r->ok)
                return emit status(id, r->err, true);
            m_groups[id] = {id, r->owner_id, r->group_name, r->group_avatar,
                            int(r->members.size()), r->profile_version};
            if (!m_groupRepo.saveSnapshot(m_groups[id], r->members))
                emit storageError(tr("群成员资料已获取，本地缓存更新失败"));
            for (const auto &member : r->members)
                if (member.user_id == m_uid)
                    m_nicknames[id] = member.group_nickname;
            emit membersReady(*r);
        }
        break;
    case MessageType::Group_remove_member_result:
        if (const auto r = Protocol::GroupRemoveMemberResult::fromJson(msg.data))
        {
            emit status(r->group_id, r->ok ? tr("已移出群聊") : r->err, !r->ok);
            if (r->ok)
                requestProfile(r->group_id);
        }
        break;
    case MessageType::Group_leave_result:
        if (const auto r = Protocol::GroupLeaveResult::fromJson(msg.data))
        {
            if (r->ok)
                forget(r->group_id, false);
            else
            {
                emit status(r->group_id, r->err, true);
                emit notice(r->err);
            }
        }
        break;
    case MessageType::Group_dissolve_result:
        if (const auto r = Protocol::GroupDissolveResult::fromJson(msg.data))
        {
            if (r->ok)
                forget(r->group_id, true);
            else
            {
                emit status(r->group_id, r->err, true);
                emit notice(r->err);
            }
        }
        break;
    case MessageType::Group_transfer_owner_result:
        if (const auto r = Protocol::GroupTransferOwnerResult::fromJson(msg.data))
        {
            if (r->ok)
            {
                m_groups[r->group_id].owner_id = r->to_id;
                emit infoChanged(r->group_id);
            }
            else
                emit notice(r->err);
            emit status(r->group_id, r->ok ? tr("群主已转移") : r->err, !r->ok);
        }
        break;
    case MessageType::Group_nickname_result:
        if (const auto r = Protocol::GroupNicknameResult::fromJson(msg.data))
        {
            if (!r->ok)
                return emit nicknameError(r->group_id, r->err);
            m_nicknames[r->group_id] = r->nickname;
            emit nicknameSaved(r->group_id, r->nickname);
            emit status(r->group_id, tr("群昵称已保存"), false);
        }
        break;
    case MessageType::Group_rename_result:
        if (const auto r = Protocol::GroupRenameResult::fromJson(msg.data))
        {
            if (r->ok)
            {
                auto &g = m_groups[r->group_id];
                g.name = r->name;
                if (!r->avatar.isEmpty())
                    g.avatar = r->avatar;
                emit changed();
            }
            emit infoChanged(r->group_id);
            emit status(r->group_id, r->ok ? tr("群资料已更新") : r->err, !r->ok);
        }
        break;
    case MessageType::Group_invite_result:
        if (const auto r = Protocol::GroupInviteResult::fromJson(msg.data);
            r && r->group_id == m_inviteGroup && m_invites.remove(msg.request_id))
        {
            if (r->ok)
            {
                ++m_ok;
                m_added += r->added;
            }
            else
                m_errors.append(r->message.isEmpty() ? tr("邀请失败") : r->message);
            if (!inviting())
            {
                if (m_added)
                    requestProfile(m_inviteGroup);
                finishInvites();
            }
        }
        break;
    default:
        break;
    }
}
