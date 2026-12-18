#include "contactpresenter.h"
#include "grouppresenter.h"
#include <QTimer>
#include <algorithm>
#include <utility>

using Protocol::MessageType;

ContactPresenter::ContactPresenter(LocalStore &store, qint64 uid, RequestSender sender)
    : m_friendRepo(store.friendRepo), m_uid(uid), m_send(std::move(sender)) {}

void ContactPresenter::refresh()
{
    m_send(MessageType::Friend_list, {});
}

void ContactPresenter::refreshRequests()
{
    m_send(MessageType::Friend_request_list, {});
}

void ContactPresenter::reply(qint64 from, bool accept)
{
    if (!m_send(MessageType::Friend_request_reply, Protocol::FriendRequestReply{from, accept}.toJson()).isEmpty())
    {
        m_pending_requests.remove(from);
        emit changed();
    }
}

Protocol::FriendInfo ContactPresenter::profile(qint64 uid) const
{
    auto info = m_friends.value(uid);
    if (!m_friends.contains(uid) && m_friendRepo.isOpen())
        m_friendRepo.userProfile(uid, info);
    info.id = uid;
    if (info.avatar.isEmpty())
        info.avatar = avatar(uid);
    return info;
}

void ContactPresenter::requestProfile(qint64 uid)
{
    if (uid <= 0 || m_loading.contains(uid))
        return;
    const auto id = m_send(MessageType::Friend_profile, Protocol::FriendProfileRequest{uid}.toJson());
    if (id.isEmpty())
        return;
    m_loading.insert(uid, id);
    QTimer::singleShot(3000, this, [this, uid, id] {
        if (m_loading.value(uid) == id)
            m_loading.remove(uid);
    });
}

void ContactPresenter::settings(qint64 uid, const QString &remark, bool muted, bool blocked)
{
    Protocol::FriendSettingsRequest req{uid, remark, muted, blocked};
    if (m_send(MessageType::Friend_settings_update, req.toJson()).isEmpty())
        emit settingsSaved(Protocol::FriendSettingsResult{false, tr("未连接服务器，设置未保存"), uid});
}

void ContactPresenter::remove(qint64 uid)
{
    if (m_send(MessageType::Friend_delete, Protocol::FriendDeleteRequest{uid}.toJson()).isEmpty())
        emit removed(uid, false, tr("未连接服务器"));
}

void ContactPresenter::updateSelf(const QString &name, const QString &account,
                                  const QString &signature, const QString &avatar)
{
    if (!name.isEmpty() && !account.isEmpty())
        m_send(MessageType::Profile_update, Protocol::ProfileUpdateRequest{name, signature, avatar, account}.toJson());
}

void ContactPresenter::handleMessage(const Protocol::MessageData &msg)
{
    switch (msg.type)
    {
    case MessageType::Friend_list:
    {
        const auto res = Protocol::FriendListResponse::fromJson(msg.data);
        if (!res)
            break;
        if (!m_friendRepo.upsertUserProfiles(res->friends))
            emit storageError(tr("资料已更新，本地缓存保存失败"));
        const QSet<qint64> previous(m_friend_order.cbegin(), m_friend_order.cend());
        QSet<qint64> added;
        m_friends.clear();
        m_friend_order.clear();
        for (const auto &f : res->friends)
        {
            // 互相申请时任一方通过，服务端会同时处理反向申请。
            m_pending_requests.remove(f.id);
            m_friends.insert(f.id, f);
            m_friend_order.append(f.id);
            m_avatar_by_user.insert(f.id, f.avatar);
            m_online_by_user.insert(f.id, f.online);
            if (m_loaded && !previous.contains(f.id))
                added.insert(f.id);
        }
        m_loaded = true;
        emit listReady(res->friends, added);
        emit changed();
        break;
    }
    case MessageType::Friend_delete_result:
        if (const auto r = Protocol::FriendDeleteResult::fromJson(msg.data))
        {
            if (r->ok)
            {
                m_friends.remove(r->to_id);
                m_friend_order.removeAll(r->to_id);
                emit changed();
            }
            emit removed(r->to_id, r->ok, r->err);
        }
        break;
    case MessageType::Friend_request_push:
        if (const auto r = Protocol::FriendRequestPush::fromJson(msg.data))
        {
            m_pending_requests.insert(r->from_id, *r);
            emit changed();
        }
        break;
    case MessageType::Friend_request_list_result:
        if (const auto list = Protocol::FriendRequestList::fromJson(msg.data))
        {
            m_pending_requests.clear();
            for (const auto &r : list->requests)
                m_pending_requests.insert(r.from_id, r);
            emit changed();
        }
        break;
    case MessageType::Profile_update_result:
        if (const auto r = Protocol::ProfileUpdateResult::fromJson(msg.data))
        {
            if (r->ok)
            {
                cacheAvatar(m_uid, r->avatar);
                if (!LocalStore::saveAccountInfo(m_uid, r->account, r->nickname, r->avatar, r->signature))
                    emit storageError(tr("资料已更新，本地缓存保存失败"));
            }
            emit selfUpdated(*r);
        }
        break;
    case MessageType::Profile_updated:
        if (const auto p = Protocol::ProfileUpdated::fromJson(msg.data); p && p->uid != m_uid)
        {
            auto info = profile(p->uid);
            info.id = p->uid;
            info.account = p->account;
            info.nickname = p->nickname;
            info.signature = p->signature;
            info.avatar = p->avatar;
            cacheAvatar(info.id, info.avatar);
            if (!m_friendRepo.upsertUserProfiles({info}))
                emit storageError(tr("资料已更新，本地缓存保存失败"));
            if (m_friends.contains(info.id))
                m_friends[info.id] = info;
            emit profileReady(info);
            emit changed();
        }
        break;
    case MessageType::Presence_update:
        if (const auto p = Protocol::PresenceUpdate::fromJson(msg.data))
        {
            m_online_by_user[p->uid] = p->online;
            if (m_friends.contains(p->uid))
                m_friends[p->uid].online = p->online;
            emit presence(p->uid, p->online);
        }
        break;
    case MessageType::Typing:
        if (const auto e = Protocol::TypingEvent::fromJson(msg.data))
            emit typing(e->from_id, e->peer_type, e->peer_id, e->typing);
        break;
    case MessageType::Friend_profile_result:
        if (const auto r = Protocol::FriendProfileResult::fromJson(msg.data))
        {
            m_loading.remove(r->uid);
            if (!r->ok)
                break;
            const auto &f = r->profile;
            m_loading.remove(f.id);
            m_online_by_user[f.id] = f.online;
            cacheAvatar(f.id, f.avatar);
            m_friends.insert(f.id, f);
            if (!m_friendRepo.upsertUserProfiles({f}))
                emit storageError(tr("资料已更新，本地缓存保存失败"));
            emit profileReady(f);
            emit changed();
        }
        break;
    case MessageType::Friend_settings_result:
        if (const auto r = Protocol::FriendSettingsResult::fromJson(msg.data))
        {
            if (r->ok)
            {
                if (m_friends.contains(r->uid))
                {
                    auto &f = m_friends[r->uid];
                    f.remark = r->remark;
                    f.muted = r->muted;
                    f.blocked = r->blocked;
                }
                if (!m_friendRepo.updateFriendSettings(r->uid, r->remark, r->muted, r->blocked))
                    emit storageError(tr("资料已更新，本地缓存保存失败"));
                emit changed();
            }
            emit settingsSaved(*r);
        }
        break;
    default:
        break;
    }
}

QList<Protocol::FriendInfo> ContactPresenter::inviteCandidates() const
{
    QList<Protocol::FriendInfo> candidates;
    for (qint64 id : m_friend_order)
        if (id != m_uid)
            candidates.append(m_friends.value(id));
    std::sort(candidates.begin(), candidates.end(),
              [](const Protocol::FriendInfo &a, const Protocol::FriendInfo &b)
    {
        const QString an = a.nickname.isEmpty() ? a.account : a.nickname;
        const QString bn = b.nickname.isEmpty() ? b.account : b.nickname;
        return an.localeAwareCompare(bn) < 0;
    });

    return candidates;
}

ContactPresenter::Panel ContactPresenter::panel(const GroupPresenter &directory) const
{
    Panel result;
    QList<Protocol::FriendInfo> friends;
    for (qint64 id : m_friend_order)
    {
        const auto it = m_friends.constFind(id);
        if (it == m_friends.constEnd())
            continue;
        Protocol::FriendInfo info = it.value();
        info.id = id;
        friends.append(info);
    }
    result.friends = std::move(friends);

    QList<ContactGroupItem> groups;
    for (qint64 id : directory.order())
    {
        ContactGroupItem item;
        item.id = id;
        item.name = directory.displayName(id);
        if (item.name.isEmpty())
            item.name = QStringLiteral("群聊 #%1").arg(id);
        item.avatar = directory.avatar(id);
        groups.append(item);
    }
    result.groups = std::move(groups);

    // 申请人如果是已知好友/本地缓存里有资料，就把头像补上
    auto fillApplicant = [this](qint64 uid, QString &nickname,
                                QString &account, QString &avatar)
    {
        if (m_friends.contains(uid))
        {
            const Protocol::FriendInfo &f = m_friends.value(uid);
            if (nickname.isEmpty())
                nickname = f.nickname;
            if (account.isEmpty())
                account = f.account;
            if (avatar.isEmpty())
                avatar = f.avatar;
        }

        Protocol::FriendInfo cached;
        if (m_friendRepo.isOpen() && m_friendRepo.userProfile(uid, cached))
        {
            if (nickname.isEmpty())
                nickname = cached.nickname;
            if (account.isEmpty())
                account = cached.account;
            if (avatar.isEmpty())
                avatar = cached.avatar;
        }
        if (avatar.isEmpty())
            avatar = m_avatar_by_user.value(uid);
        if (nickname.isEmpty())
            nickname = account;
        if (nickname.isEmpty())
            nickname = QStringLiteral("用户 #%1").arg(uid);
    };

    QList<ContactFriendRequestItem> friend_requests;
    QList<qint64> request_ids = m_pending_requests.keys();
    std::sort(request_ids.begin(), request_ids.end(), [this](qint64 a, qint64 b)
    {
        const qint64 ta = m_pending_requests.value(a).ts;
        const qint64 tb = m_pending_requests.value(b).ts;
        if (ta != tb)
            return ta > tb;
        return a < b;
    });
    for (qint64 id : request_ids)
    {
        const Protocol::FriendRequestPush &r = m_pending_requests.value(id);
        ContactFriendRequestItem item;
        item.from_id = id;
        item.account = r.from_account;
        item.nickname = r.from_nickname;
        item.message = r.message;
        fillApplicant(id, item.nickname, item.account, item.avatar);
        friend_requests.append(item);
    }
    result.friendRequests = std::move(friend_requests);

    QList<ContactGroupRequestItem> group_requests;
    QStringList keys = directory.requests().keys();
    std::sort(keys.begin(), keys.end(), [&directory](const QString &a, const QString &b)
    {
        const Protocol::GroupRequestPush ra = directory.requests().value(a);
        const Protocol::GroupRequestPush rb = directory.requests().value(b);
        if (ra.ts != rb.ts)
            return ra.ts > rb.ts;
        return a < b;
    });
    for (const QString &key : keys)
    {
        const Protocol::GroupRequestPush &r = directory.requests().value(key);
        ContactGroupRequestItem item;
        item.group_id = r.group_id;
        item.from_id = r.from_id;
        item.account = r.from_account;
        item.nickname = r.from_nickname;
        item.message = r.message;
        item.group_name = directory.displayName(r.group_id);
        if (item.group_name.isEmpty())
            item.group_name = r.group_name;
        fillApplicant(item.from_id, item.nickname, item.account, item.avatar);
        group_requests.append(item);
    }
    result.groupRequests = std::move(group_requests);
    return result;
}
