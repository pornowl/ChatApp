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
    bool historyOnly = false;
    if (ok && focus_local_id > 0 && std::none_of(history.cbegin(), history.cend(),
            [focus_local_id](const LocalMessage &m) { return m.local_id == focus_local_id; }))
    {
        auto around = m_messageRepo.messagesAround(int(type), id, focus_local_id, 200, &ok);
        if (!around.isEmpty())
        {
            history = std::move(around);
            historyOnly = true;
        }
    }
    if (!ok)
    {
        emit storageError(tr("聊天记录读取失败，未切换会话"));
        return false;
    }
    m_type = type;
    m_peer = id;
    m_historyOnly = historyOnly;
    m_view.showConversation(type, id, title, history);
    // 搜索定位在渲染后执行，不能在滚动前就清空未读。
    if (focus_local_id <= 0)
        resume();
    return true;
}

void ChatPresenter::displayUnread(ContactType type, qint64 peer, int count)
{
    if (count > 0 && type == ContactType::Friend && m_view.isFriendMuted(peer))
        count = 0;
    m_view.setUnread(conversationKey(type, peer), count);
}

void ChatPresenter::refreshUnread(ContactType type, qint64 peer)
{
    const auto count = m_messageRepo.unreadCount(int(type), peer);
    if (!count)
        return emit storageError(tr("未读消息数量读取失败"));
    displayUnread(type, peer, *count);
}

void ChatPresenter::restoreUnread()
{
    bool ok = false;
    const auto rows = m_messageRepo.unreadCounts(&ok);
    if (!ok)
        return emit storageError(tr("未读消息数量读取失败"));
    for (const auto &row : rows)
        displayUnread(static_cast<ContactType>(row.type), row.peer, row.count);
}

void ChatPresenter::resume()
{
    if (m_peer <= 0 || m_historyOnly || !m_view.isChatPageVisible())
        return;
    if (m_messages.readConversation(m_type, m_peer))
        displayUnread(m_type, m_peer, 0);
    else
        refreshUnread(m_type, m_peer);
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
    if (m_type == type && m_peer == id)
    {
        m_peer = 0;
        m_type = ContactType::Friend;
        m_historyOnly = false;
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

    if (active && !m_historyOnly && m_view.isChatPageVisible())
        resume();
    else
        refreshUnread(type, peer);
}
