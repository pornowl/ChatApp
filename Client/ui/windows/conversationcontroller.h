#pragma once

#include "presenters/chatpresenter.h"

class ChatPage;
class ConversationList;
class MessageRenderer;
class ContactPresenter;
class GroupPresenter;

// ChatPresenter 维护当前会话及未读状态，控制器负责把变化同步到列表和聊天页。
class ConversationController : public QObject, private ChatView
{
    Q_OBJECT
public:
    using ContactType = MessageService::ContactType;

    ConversationController(ConversationList &list, ChatPage &page, MessageRenderer &renderer,
                           ContactPresenter &contacts, GroupPresenter &groups,
                           MessageService &messages, LocalStore &store, qint64 uid);

    void restore();
    void open(ContactType type, qint64 id, const QString &fallback = {}, qint64 localId = 0);
    void resume() { m_chat.resume(); }
    bool send(const QString &body, int kind);
    ContactType peerType() const { return m_chat.peerType(); }
    qint64 peerId() const { return m_chat.peerId(); }
    QString currentKey() const { return m_chat.currentKey(); }
    QString displayName(ContactType type, qint64 id) const;

signals:
    void storageError(const QString &reason);
    void opening();
    void activeRemoved();

private:
    void bindContacts();
    void bindGroups();
    void remove(ContactType type, qint64 id);
    struct Profile {
        QString name;
        QString avatar;
    };
    Profile resolve(ContactType type, qint64 id, const QString &fallback) const;
    void ensureConversation(ContactType type, qint64 id, const Profile &profile);
    void updateContactName(ContactType type, qint64 id, const QString &name);
    void updatePreview(const QString &key, const LocalMessage &message);
    void refreshProfiles(ContactType type, qint64 peer);
    void updatePresence(qint64 uid, bool online);
    void showTyping(qint64 uid, int peerType, qint64 peer, bool typing);

    bool isChatPageVisible() const override;
    bool isFriendMuted(qint64 uid) const override;
    void setUnread(const QString &key, int count) override;
    void showConversation(ContactType type, qint64 id, const QString &title,
                          const QList<LocalMessage> &history) override;
    void showIncoming(ContactType type, qint64 peer, const LocalMessage &message,
                      bool profile_missing, bool active) override;
    void showOutgoing(const LocalMessage &message) override;
    void showSent(ContactType type, qint64 peer, const LocalMessage &message) override;
    void showFailure(const QString &request, const QString &reason) override;
    void showState(qint64 id, int state) override;

    ConversationList &m_list;
    ChatPage &m_page;
    MessageRenderer &m_renderer;
    ContactPresenter &m_contacts;
    GroupPresenter &m_groups;
    LocalStore &m_store;
    const qint64 m_uid;
    ChatPresenter m_chat;
};
