#include "chatpresenter.h"

#include <algorithm>
#include <utility>

ChatPresenter::ChatPresenter(ChatView &view, MessageService &messages, LocalStore &store, qint64 uid)
    : m_view(view), m_messages(messages), m_messageRepo(store.messageRepo),
      m_conversationRepo(store.conversationRepo), m_uid(uid)
{
    connect(&messages, &MessageService::received, this, &ChatPresenter::receive);
    connect(&messages, &MessageService::outgoingReady, this,
            [this](const LocalMessage &m) { m_view.showOutgoing(m); });
    connect(&messages, &MessageService::failed, this,
            [this](const QString &request, const QString &reason) { m_view.showFailure(request, reason); });
    connect(&messages, &MessageService::stateChanged, this,
            [this](qint64 id, int state) { m_view.showState(id, state); });
    connect(&messages, &MessageService::sent, this,
            [this](ContactType type, qint64 peer, const LocalMessage &m) {
        m_view.showSent(type, peer, m);
    });
}

QString ChatPresenter::conversationKey(ContactType type, qint64 id)
{
    const QChar prefix = type == ContactType::Group ? QLatin1Char('G') : QLatin1Char('F');
    return QString(prefix) + QLatin1Char(':') + QString::number(id);
}

bool ChatPresenter::open(ContactType type, qint64 id, const QString &title, qint64 focus_local_id)
{
    if (id <= 0)
        return false;
    bool ok = false;
    auto history = m_messageRepo.messages(int(type), id, 200, &ok);
    if (ok && focus_local_id > 0 && std::none_of(history.cbegin(), history.cend(),
            [focus_local_id](const LocalMessage &m) { return m.local_id == focus_local_id; }))
    {
        auto around = m_messageRepo.messagesAround(int(type), id, focus_local_id, 200, &ok);
        if (!around.isEmpty())
            history = std::move(around);
    }
    if (!ok)
    {
        emit storageError(tr("聊天记录读取失败，未切换会话"));
        return false;
    }
    m_type = type;
    m_peer = id;
    m_pending_reads.clear();
    m_view.showConversation(type, id, title, history);
    if (type == ContactType::Friend && id != m_uid)
    {
        for (const auto &m : std::as_const(history))
            if (!m.is_self && m.server_id > 0 && m.state < int(Protocol::MessageState::Read))
                m_pending_reads.insert(m.server_id);
    }
    resume();
    return true;
}

void ChatPresenter::clearUnread(const QString &key)
{
    m_unread.remove(key);
    m_view.setUnread(key, 0);
}

void ChatPresenter::restoreUnread()
{
    bool ok = false;
    const auto rows = m_messageRepo.unreadCounts(&ok);
    if (!ok)
        return emit storageError(tr("未读消息数量读取失败"));
    for (const auto &row : rows)
    {
        const auto type = static_cast<ContactType>(row.type);
        if (type == ContactType::Friend && m_view.isFriendMuted(row.peer))
            continue;
        const auto key = conversationKey(type, row.peer);
        m_unread[key] = row.count;
        m_view.setUnread(key, row.count);
    }
}

void ChatPresenter::resume()
{
    if (m_peer <= 0 || !m_view.isChatPageVisible())
        return;
    bool ok = false;
    const auto ids = m_messageRepo.unreadIds(int(m_type), m_peer, &ok);
    if (!ok)
        return emit storageError(tr("未读消息读取失败"));
    for (auto id : ids)
        m_pending_reads.insert(id);
    while (!m_pending_reads.isEmpty())
    {
        const auto id = *m_pending_reads.cbegin();
        if (!markRead(m_type, id))
            return;
        m_pending_reads.remove(id);
    }
    clearUnread(currentKey());
}

bool ChatPresenter::markRead(ContactType type, qint64 id)
{
    if (type == ContactType::Friend)
        return m_messages.reportState(id, Protocol::MessageState::Read);
    if (m_messageRepo.setState(int(type), id, int(Protocol::MessageState::Read)))
        return true;
    emit storageError(tr("群聊阅读进度保存失败"));
    return false;
}

bool ChatPresenter::remove(ContactType type, qint64 id)
{
    bool ok = false;
    const auto pending = m_messageRepo.pendingOutgoing(&ok);
    if (!ok || !m_conversationRepo.deleteConversation(int(type), id))
    {
        emit storageError(tr("会话删除失败，聊天记录已保留"));
        return false;
    }
    for (const auto &row : pending)
        if (row.type == int(type) && row.peer == id)
            m_messages.cancel(row.message.request_id);
    m_unread.remove(conversationKey(type, id));
    if (m_type == type && m_peer == id)
    {
        m_peer = 0;
        m_type = ContactType::Friend;
        m_pending_reads.clear();
    }
    return true;
}

bool ChatPresenter::send(const QString &body, int kind)
{
    return m_peer > 0 && m_messages.send(m_type, m_peer, body, kind);
}

void ChatPresenter::receive(ContactType type, qint64 peer, const LocalMessage &m, bool profile_missing)
{
    const bool active = m_type == type && m_peer == peer;
    m_view.showIncoming(type, peer, m, profile_missing, active);
    if (m.is_self || (type == ContactType::Friend && peer == m_uid))
        return;

    const QString key = conversationKey(type, peer);
    const bool viewing = active && m_view.isChatPageVisible();
    if (viewing && m.server_id > 0 && markRead(type, m.server_id))
        return;
    if (type == ContactType::Group || !m_view.isFriendMuted(peer))
        m_view.setUnread(key, ++m_unread[key]);
}
