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

void ChatPresenter::open(ContactType type, qint64 id, const QString &title, qint64 focus_local_id)
{
    if (id <= 0)
        return;
    m_type = type;
    m_peer = id;
    m_pending_reads.clear();

    QList<LocalMessage> history;
    if (m_messageRepo.isOpen())
    {
        history = m_messageRepo.messages(int(type), id);
        // 搜索结果可能早于最近一页，仅在需要时重新定位。
        if (focus_local_id > 0 && std::none_of(history.cbegin(), history.cend(),
                [focus_local_id](const LocalMessage &m) { return m.local_id == focus_local_id; }))
        {
            auto around = m_messageRepo.messagesAround(int(type), id, focus_local_id, 200);
            if (!around.isEmpty())
                history = std::move(around);
        }
    }

    m_view.showConversation(type, id, title, history);
    if (type == ContactType::Friend && id != m_uid)
    {
        for (const auto &m : std::as_const(history))
            if (!m.is_self && m.server_id > 0 && m.state < int(Protocol::MessageState::Read))
                m_pending_reads.insert(m.server_id);
    }
    resume();
}

void ChatPresenter::clearUnread(const QString &key)
{
    m_unread.remove(key);
    m_view.setUnread(key, 0);
}

void ChatPresenter::restoreUnread()
{
    for (const auto &row : m_messageRepo.unreadCounts())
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
    clearUnread(currentKey());
    // 通讯录遮住聊天页时，当前会话仍会追加气泡，返回后才上报已读。
    // 未读范围可能大于当前历史窗口，按本地落库状态补齐。
    for (auto id : m_messageRepo.unreadIds(int(m_type), m_peer))
    {
        if (m_type == ContactType::Group)
            m_messageRepo.setState(int(m_type), id, int(Protocol::MessageState::Read));
        else
            m_pending_reads.insert(id);
    }
    const auto pending = std::exchange(m_pending_reads, {});
    for (qint64 id : pending)
        m_messages.reportState(id, Protocol::MessageState::Read);
}

bool ChatPresenter::remove(ContactType type, qint64 id)
{
    const auto pending = m_messageRepo.pendingOutgoing();
    if (!m_conversationRepo.deleteConversation(int(type), id))
        return false;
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

void ChatPresenter::send(const QString &body, int kind)
{
    if (m_peer > 0)
        m_messages.send(m_type, m_peer, body, kind);
}

void ChatPresenter::receive(ContactType type, qint64 peer, const LocalMessage &m, bool profile_missing)
{
    const bool active = m_type == type && m_peer == peer;
    m_view.showIncoming(type, peer, m, profile_missing, active);
    if (m.is_self || (type == ContactType::Friend && peer == m_uid))
        return;

    const QString key = conversationKey(type, peer);
    const bool viewing = active && m_view.isChatPageVisible();
    if (viewing)
        clearUnread(key);
    else if (type == ContactType::Group || !m_view.isFriendMuted(peer))
        m_view.setUnread(key, ++m_unread[key]);

    if (viewing && m.server_id > 0)
    {
        if (type == ContactType::Friend)
            m_messages.reportState(m.server_id, Protocol::MessageState::Read);
        else
            m_messageRepo.setState(int(type), m.server_id, int(Protocol::MessageState::Read));
    }
}
