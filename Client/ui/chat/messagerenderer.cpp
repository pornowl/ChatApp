#include "messagerenderer.h"
#include "messagetimeline.h"
#include "textbubble.h"
#include "presenters/contactpresenter.h"
#include "presenters/grouppresenter.h"
#include "selfinfo.h"
#include "store/localstore.h"

#include <QFileInfo>

MessageRenderer::MessageRenderer(MessageTimeline &timeline, const SelfInfo &self, LocalStore &store,
                                 const ContactPresenter &contacts, const GroupPresenter &groups)
    : QObject(&timeline), m_timeline(timeline), m_self(self), m_store(store),
      m_contacts(contacts), m_groups(groups)
{
}

MessageRenderer::Sender MessageRenderer::selfProfile(ContactType type, qint64 peer) const
{
    const auto nickname = type == ContactType::Group ? m_groups.nickname(peer) : QString();
    return {nickname.isEmpty() ? m_self.nickname : nickname, m_self.avatar};
}

std::optional<MessageRenderer::Sender> MessageRenderer::lookupProfile(
    ContactType type, qint64 peer, qint64 uid) const
{
    if (uid == m_self.uid)
        return selfProfile(type, peer);
    if (type == ContactType::Group)
    {
        Protocol::GroupMemberInfo member;
        if (!m_store.groupRepo.groupMemberProfile(peer, uid, member))
            return std::nullopt;
        auto name = member.group_nickname.isEmpty() ? member.nickname : member.group_nickname;
        return Sender{name.isEmpty() ? member.account : name, member.avatar};
    }

    Protocol::FriendInfo info;
    if (!m_store.friendRepo.userProfile(uid, info))
        return std::nullopt;
    return Sender{info.nickname.isEmpty() ? info.account : info.nickname, info.avatar};
}

// 仅在本轮渲染内复用查询结果，下一次资料快照到达后重新读取。
std::optional<MessageRenderer::Sender> MessageRenderer::cachedProfile(
    Profiles &profiles, ContactType type, qint64 peer, qint64 uid) const
{
    if (uid <= 0)
        return std::nullopt;
    if (!profiles.contains(uid))
        profiles.insert(uid, lookupProfile(type, peer, uid));
    return profiles.value(uid);
}

TextBubble *MessageRenderer::append(ContactType type, const LocalMessage &m, const Sender &sender)
{
    const bool group = type == ContactType::Group;
    int state = m.is_self ? m.state : MessageTimeline::StateNone;
    if (group && m.is_self)
        state = m.state < 0 ? -1 : (m.server_id > 0 ? 1 : 0);

    const auto uid = m.is_self ? m_self.uid : m.sender_id;
    auto *bubble = m_timeline.addBubble(sender.name, m.body, m.is_self,
                                       QDateTime::fromMSecsSinceEpoch(m.ts), state,
                                       sender.avatar, m.kind, uid);

    // 私聊与群聊的服务端 ID 可能重复，只有私聊接收送达、已读回执。
    const auto pending = m.is_self && state <= 0 ? m.request_id : QString();
    m_timeline.indexMessage(bubble, m.local_id, group ? 0 : m.server_id, pending);
    return bubble;
}

void MessageRenderer::renderHistory(ContactType type, qint64 peer, const QString &title,
                                    const QList<LocalMessage> &history)
{
    Profiles profiles;
    for (const auto &m : history)
    {
        const auto uid = m.is_self ? m_self.uid : m.sender_id;
        auto sender = cachedProfile(profiles, type, peer, uid)
                          .value_or(Sender{m.sender_name, m.sender_avatar});
        if (sender.name.isEmpty())
            sender.name = title;
        if (sender.avatar.isEmpty())
            sender.avatar = m_contacts.avatar(uid > 0 ? uid : peer);

        auto *bubble = append(type, m, sender);
        if (bubble->isImageAttachment())
            emit imageRequested(bubble->fileId());
        if (!m.is_self && !bubble->fileId().isEmpty())
            restoreFile(bubble, m);
    }
}

void MessageRenderer::renderIncoming(ContactType type, qint64 peer, const LocalMessage &m)
{
    if (type == ContactType::Friend && peer == m_self.uid)
    {
        // 本地回显沿用发送消息的数据，不能覆盖发送气泡的本地索引。
        auto echo = m;
        echo.local_id = 0;
        append(type, echo, selfProfile(type, peer));
        return;
    }

    Sender sender{m.sender_name, m.sender_avatar};
    if (m.is_self)
        sender = selfProfile(type, peer);
    else if (sender.avatar.isEmpty())
        sender.avatar = m_contacts.avatar(m.sender_id > 0 ? m.sender_id : peer);

    auto *bubble = append(type, m, sender);
    if (bubble->isImageAttachment())
        emit imageRequested(bubble->fileId());
}

void MessageRenderer::renderOutgoing(ContactType type, qint64 peer, const LocalMessage &m)
{
    // 上传成功后直接使用本地图片数据，避免再次下载。
    append(type, m, selfProfile(type, peer));
}

void MessageRenderer::refreshProfiles(ContactType type, qint64 peer)
{
    Profiles profiles;
    for (auto *bubble : m_timeline.bubbles())
    {
        const auto uid = bubble->senderId();
        if (type == ContactType::Friend && uid != peer)
            continue;
        if (auto sender = cachedProfile(profiles, type, peer, uid))
            bubble->setSenderProfile(sender->name, sender->avatar);
    }
}

void MessageRenderer::restoreFile(TextBubble *bubble, const LocalMessage &m)
{
    const auto id = bubble->fileId();
    QString path = m.file_path;
    if (path.isEmpty() || !QFileInfo(path).isFile())
        path = LocalStore::downloadFilePath(id, bubble->fileName());

    if (QFileInfo(path).isFile())
    {
        bubble->setFileDownloaded();
        if ((!m.file_downloaded || path != m.file_path) && !m_store.messageRepo.markFileDownloaded(id, path))
            emit storageError(tr("本地下载记录保存失败"));
    }
    else if (m.file_downloaded && !m_store.messageRepo.clearFileDownloaded(id))
        emit storageError(tr("本地下载记录清除失败"));
}
