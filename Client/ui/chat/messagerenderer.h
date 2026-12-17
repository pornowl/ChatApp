#pragma once

#include "services/messageservice.h"
#include <optional>

class ContactPresenter;
class GroupPresenter;
class MessageTimeline;
class TextBubble;
struct SelfInfo;

class MessageRenderer : public QObject
{
    Q_OBJECT
public:
    using ContactType = MessageService::ContactType;

    MessageRenderer(MessageTimeline &timeline, const SelfInfo &self, LocalStore &store,
                    const ContactPresenter &contacts, const GroupPresenter &groups);

    void renderHistory(ContactType type, qint64 peer, const QString &title,
                       const QList<LocalMessage> &history);
    void renderIncoming(ContactType type, qint64 peer, const LocalMessage &message);
    void renderOutgoing(ContactType type, qint64 peer, const LocalMessage &message);
    void refreshProfiles(ContactType type, qint64 peer);

signals:
    void storageError(const QString &reason);
    void imageRequested(const QString &fileId);

private:
    struct Sender {
        QString name;
        QString avatar;
    };
    using Profiles = QHash<qint64, std::optional<Sender>>;

    Sender selfProfile(ContactType type, qint64 peer) const;
    std::optional<Sender> lookupProfile(ContactType type, qint64 peer, qint64 uid) const;
    std::optional<Sender> cachedProfile(Profiles &profiles, ContactType type, qint64 peer, qint64 uid) const;
    TextBubble *append(ContactType type, const LocalMessage &message, const Sender &sender);
    void restoreFile(TextBubble *bubble, const LocalMessage &message);

    MessageTimeline &m_timeline;
    const SelfInfo &m_self;
    LocalStore &m_store;
    const ContactPresenter &m_contacts;
    const GroupPresenter &m_groups;
};
