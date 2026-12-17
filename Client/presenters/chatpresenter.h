#pragma once

#include "../services/messageservice.h"
#include <QSet>

// 视图只暴露聊天页面需要的操作，测试时无需创建 QWidget。
class ChatView
{
public:
    using ContactType = MessageService::ContactType;
    virtual ~ChatView() = default;
    virtual bool isChatPageVisible() const = 0;
    virtual bool isFriendMuted(qint64 uid) const = 0;
    virtual void setUnread(const QString &key, int count) = 0;
    virtual void showConversation(ContactType type, qint64 id, const QString &title,
                                  const QList<LocalMessage> &history) = 0;
    virtual void showIncoming(ContactType type, qint64 peer, const LocalMessage &message,
                              bool profile_missing, bool active) = 0;
    virtual void showOutgoing(const LocalMessage &message) = 0;
    virtual void showSent(ContactType type, qint64 peer, const LocalMessage &message) = 0;
    virtual void showFailure(const QString &request, const QString &reason) = 0;
    virtual void showState(qint64 id, int state) = 0;
};

class ChatPresenter : public QObject
{
    Q_OBJECT
public:
    using ContactType = ChatView::ContactType;
    ChatPresenter(ChatView &view, MessageService &messages, LocalStore &store, qint64 uid);

    static QString conversationKey(ContactType type, qint64 id);
    ContactType peerType() const { return m_type; }
    qint64 peerId() const { return m_peer; }
    QString currentKey() const { return m_peer > 0 ? conversationKey(m_type, m_peer) : QString(); }

    bool open(ContactType type, qint64 id, const QString &title, qint64 focus_local_id = 0);
    void restoreUnread();
    bool remove(ContactType type, qint64 id);
    void resume();
    bool send(const QString &body, int kind);
    void clearUnread(const QString &key);

signals:
    void storageError(const QString &reason);

private:
    bool markRead(ContactType type, qint64 id);
    void receive(ContactType type, qint64 peer, const LocalMessage &message, bool profile_missing);

    ChatView &m_view;
    MessageService &m_messages;
    MessageRepository &m_messageRepo;
    ConversationRepository &m_conversationRepo;
    const qint64 m_uid;
    ContactType m_type = ContactType::Friend;
    qint64 m_peer = 0;
    QHash<QString, int> m_unread;
    QSet<qint64> m_pending_reads;
};
