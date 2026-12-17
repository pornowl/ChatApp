#include "conversationcontroller.h"
#include "chatpage.h"
#include "ui/chat/conversationlist.h"
#include "ui/chat/messagerenderer.h"
#include "ui/chat/messagetimeline.h"
#include "factories/messagecontent.h"
#include "presenters/contactpresenter.h"
#include "presenters/grouppresenter.h"

namespace {
QString friendName(const Protocol::FriendInfo &info)
{
    if (!info.remark.isEmpty())
        return info.remark;
    return info.nickname.isEmpty() ? info.account : info.nickname;
}
}

ConversationController::ConversationController(ConversationList &list, ChatPage &page,
                                               MessageRenderer &renderer, ContactPresenter &contacts,
                                               GroupPresenter &groups, MessageService &messages,
                                               LocalStore &store, qint64 uid)
    : QObject(&page), m_list(list), m_page(page), m_renderer(renderer), m_contacts(contacts),
      m_groups(groups), m_store(store), m_uid(uid), m_chat(*this, messages, store, uid)
{
    connect(&list, &ConversationList::opened, this, [this](int type, qint64 id, const QString &title) {
        open(static_cast<ContactType>(type), id, title);
    });
    connect(&list, &ConversationList::removalRequested, this,
            [this](const QString &, int type, qint64 id) {
        remove(static_cast<ContactType>(type), id);
    });
    connect(m_page.timeline(), &MessageTimeline::latestReached, this, &ConversationController::resume,
            Qt::QueuedConnection);
    connect(&m_chat, &ChatPresenter::storageError, this, &ConversationController::storageError);
    bindContacts();
    bindGroups();
}

void ConversationController::restore()
{
    bool ok = false;
    const auto rows = m_store.conversationRepo.conversations(&ok);
    if (!ok)
        return emit storageError(tr("本地会话列表读取失败"));
    for (const auto &row : rows)
    {
        const auto type = static_cast<ContactType>(row.peer_type);
        ensureConversation(type, row.peer_id, resolve(type, row.peer_id, row.peer_name));
        m_list.setPreview(ChatPresenter::conversationKey(type, row.peer_id),
                          MessageWidgetFactory::storedPreview(row.last_text),
                          QDateTime::fromMSecsSinceEpoch(row.last_time).toString("HH:mm"), row.last_time);
    }
    m_chat.restoreUnread();
}

ConversationController::Profile ConversationController::resolve(
    ContactType type, qint64 id, const QString &fallback) const
{
    Profile result;
    if (type == ContactType::Friend)
    {
        const auto info = m_contacts.profile(id);
        result = {friendName(info), info.avatar};
    }
    else
    {
        result = {m_groups.displayName(id), m_groups.avatar(id)};
        if (result.name.isEmpty())
            result.name = m_store.groupRepo.groupRemark(id);
        Protocol::GroupInfo info;
        if ((result.name.isEmpty() || result.avatar.isEmpty()) && m_store.groupRepo.groupInfo(id, info))
        {
            if (result.name.isEmpty())
                result.name = info.name;
            if (result.avatar.isEmpty())
                result.avatar = info.avatar;
        }
    }
    if (result.name.isEmpty())
        result.name = fallback;
    if (result.name.isEmpty())
        result.name = type == ContactType::Group ? tr("群 %1").arg(id) : tr("用户 #%1").arg(id);
    return result;
}

QString ConversationController::displayName(ContactType type, qint64 id) const
{
    return resolve(type, id, {}).name;
}

void ConversationController::ensureConversation(ContactType type, qint64 id, const Profile &profile)
{
    const auto key = ChatPresenter::conversationKey(type, id);
    if (!m_list.contains(key))
        m_list.add(key, int(type), id, profile.name, profile.avatar);
}

void ConversationController::open(ContactType type, qint64 id, const QString &fallback, qint64 localId)
{
    if (id <= 0)
        return;
    const auto profile = resolve(type, id, fallback);
    if (!m_chat.open(type, id, profile.name, localId))
        return;
    if (localId > 0)
        m_page.timeline()->scrollToBubble(localId);
}

void ConversationController::remove(ContactType type, qint64 id)
{
    const auto key = ChatPresenter::conversationKey(type, id);
    if (!m_list.contains(key))
        return;
    const bool active = currentKey() == key;
    if (!m_chat.remove(type, id))
        return;
    m_list.remove(key);
    if (active)
    {
        m_page.clear();
        emit activeRemoved();
    }
}

bool ConversationController::isChatPageVisible() const
{
    return m_page.canReadMessages();
}

bool ConversationController::isFriendMuted(qint64 uid) const
{
    return m_contacts.profile(uid).muted;
}

void ConversationController::setUnread(const QString &key, int count)
{
    m_list.setUnread(key, count);
}

// ---------------------------------------------------------------- 打开会话

void ConversationController::showConversation(ContactType type, qint64 id, const QString &title,
                                              const QList<LocalMessage> &history)
{
    ensureConversation(type, id, resolve(type, id, title));
    emit opening();
    const bool is_group = type == ContactType::Group;
    m_page.open(title, is_group, !is_group && m_contacts.online(id));

    // 单聊：历史缓存缺失时补拉一次好友资料，快照回来刷新当前气泡
    if (type == ContactType::Friend)
    {
        Protocol::FriendInfo cached_profile;
        if (!m_store.friendRepo.userProfile(id, cached_profile))
            m_contacts.requestProfile(id);
    }

    if (type == ContactType::Group)
        m_groups.prepareConversation(id);

    m_renderer.renderHistory(type, id, title, history);

    m_list.select(ChatPresenter::conversationKey(type, id));
}

bool ConversationController::send(const QString &body, int kind)
{
    if (m_chat.peerId() <= 0)
        return false;

    // 发送新消息时以最新消息为准，取消尚未完成的搜索跳转定位
    m_page.timeline()->followLatest();
    return m_chat.send(body, kind);
}

void ConversationController::showOutgoing(const LocalMessage &m)
{
    m_renderer.renderOutgoing(m_chat.peerType(), m_chat.peerId(), m);
    updatePreview(m_chat.currentKey(), m);
}

void ConversationController::showFailure(const QString &request, const QString &reason)
{
    m_page.timeline()->showFailure(request, reason);
}

void ConversationController::showState(qint64 id, int state)
{
    m_page.timeline()->showState(id, state);
}

void ConversationController::showSent(ContactType type, qint64 peer, const LocalMessage &m)
{
    m_page.timeline()->showSent(m.request_id, type == ContactType::Friend ? m.server_id : 0, m.state);
    if (type == ContactType::Group)
    {
        const QString key = ChatPresenter::conversationKey(type, peer);
        // 本地发送时已创建会话，延迟到达的回执不应恢复已删除的会话。
        if (m_list.contains(key))
            updatePreview(key, m);
    }
}

void ConversationController::showIncoming(ContactType type, qint64 peer, const LocalMessage &m,
                                          bool profile_missing, bool active)
{
    const bool group = type == ContactType::Group;
    if (!group && peer == m_uid)
    {
        if (active)
            m_renderer.renderIncoming(type, peer, m);
        return;
    }

    if (profile_missing && !m.is_self)
    {
        if (group)
            m_groups.requestProfile(peer);
        else
            m_contacts.requestProfile(peer);
    }
    if (active)
        m_renderer.renderIncoming(type, peer, m);

    const auto key = ChatPresenter::conversationKey(type, peer);
    if (!group || !m_list.contains(key))
    {
        const auto profile = resolve(type, peer, group ? QString() : m.sender_name);
        ensureConversation(type, peer, profile);
        if (!group)
            updateContactName(type, peer, profile.name);
    }
    updatePreview(key, m);
}

void ConversationController::updatePreview(const QString &key, const LocalMessage &m)
{
    m_list.setPreview(key, MessageWidgetFactory::previewText(m.body, m.kind),
                      QDateTime::fromMSecsSinceEpoch(m.ts).toString("HH:mm"), m.ts);
}

void ConversationController::refreshProfiles(ContactType type, qint64 peer)
{
    if (peer > 0 && m_chat.peerType() == type && m_chat.peerId() == peer)
        m_renderer.refreshProfiles(type, peer);
}

void ConversationController::updateContactName(ContactType type, qint64 id, const QString &name)
{
    if (name.isEmpty())
        return;

    const auto key = ChatPresenter::conversationKey(type, id);
    if (!m_list.contains(key))
        return;
    if (!m_store.conversationRepo.upsertConversation(int(type), id, name))
        emit storageError(tr("会话名称已更新，本地缓存保存失败"));
    m_list.setName(key, name);

    if (key == m_chat.currentKey())
        m_page.setName(name);
}

void ConversationController::bindContacts()
{
    connect(&m_contacts, &ContactPresenter::typing, this, &ConversationController::showTyping);
    connect(&m_contacts, &ContactPresenter::presence, this, &ConversationController::updatePresence);
    connect(&m_contacts, &ContactPresenter::listReady, this,
            [this](const QList<Protocol::FriendInfo> &friends, const QSet<qint64> &added) {
        refreshProfiles(ContactType::Friend, m_chat.peerId());
        for (const auto &f : friends)
        {
            const auto key = ChatPresenter::conversationKey(ContactType::Friend, f.id);
            const auto name = friendName(f);
            if (added.contains(f.id) && !m_list.contains(key))
            {
                ensureConversation(ContactType::Friend, f.id, {name, f.avatar});
                m_list.setPreview(key, {}, {}, 0);
            }
            if (m_list.contains(key))
            {
                updateContactName(ContactType::Friend, f.id, name);
                m_list.setAvatar(key, f.avatar, name);
            }
        }
        m_chat.restoreUnread();
    });
    connect(&m_contacts, &ContactPresenter::profileReady, this,
            [this](const Protocol::FriendInfo &f) {
        const auto name = friendName(f);
        if (m_contacts.friends().contains(f.id))
            updateContactName(ContactType::Friend, f.id, name);
        const auto key = ChatPresenter::conversationKey(ContactType::Friend, f.id);
        m_list.setAvatar(key, f.avatar, name);
        refreshProfiles(ContactType::Friend, f.id);
        updatePresence(f.id, m_contacts.online(f.id));
    });
    connect(&m_contacts, &ContactPresenter::settingsSaved, this,
            [this](const Protocol::FriendSettingsResult &r) {
        if (r.ok)
        {
            m_chat.refreshUnread(ContactType::Friend, r.uid);
            updateContactName(ContactType::Friend, r.uid, displayName(ContactType::Friend, r.uid));
        }
    });
}

void ConversationController::bindGroups()
{
    connect(&m_groups, &GroupPresenter::listReady, this, [this](const QList<Protocol::GroupInfo> &groups) {
        for (const auto &g : groups)
        {
            const auto key = ChatPresenter::conversationKey(ContactType::Group, g.group_id);
            if (!m_list.contains(key))
                continue;
            const auto name = displayName(ContactType::Group, g.group_id);
            updateContactName(ContactType::Group, g.group_id, name);
            m_list.setAvatar(key, g.avatar, name);
        }
    });
    connect(&m_groups, &GroupPresenter::membersReady, this,
            [this](const Protocol::GroupMemberListResult &r) {
        for (const auto &member : r.members)
            if (!member.avatar.isEmpty())
                m_contacts.cacheAvatar(member.user_id, member.avatar);

        refreshProfiles(ContactType::Group, r.group_id);
    });

    connect(&m_groups, &GroupPresenter::infoChanged, this, [this](qint64 id) {
        const auto name = displayName(ContactType::Group, id);
        updateContactName(ContactType::Group, id, name);
        m_list.setAvatar(ChatPresenter::conversationKey(ContactType::Group, id), m_groups.avatar(id), name);
    });
}

void ConversationController::updatePresence(qint64 uid, bool online)
{
    if (uid > 0 && m_chat.peerType() == ContactType::Friend && m_chat.peerId() == uid)
        m_page.setOnline(online);
}

void ConversationController::showTyping(qint64 uid, int peer_type, qint64 peer_id, bool typing)
{
    if (peer_type == 0)
    {
        if (m_chat.peerType() == ContactType::Friend && m_chat.peerId() == uid)
            m_page.setTyping(uid, typing);
        return;
    }
    if (m_chat.peerType() != ContactType::Group || m_chat.peerId() != peer_id)
        return;

    Protocol::GroupMemberInfo profile;
    QString name;
    if (typing && m_store.groupRepo.groupMemberProfile(peer_id, uid, profile))
        name = profile.group_nickname.isEmpty() ? profile.nickname : profile.group_nickname;
    m_page.setTyping(uid, typing, name);
}
