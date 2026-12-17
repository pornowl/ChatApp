#pragma once

#include "requestsender.h"
#include "contactitems.h"
#include "../store/localstore.h"
#include <QObject>
#include <QSet>

class GroupPresenter;

class ContactPresenter : public QObject
{
    Q_OBJECT
public:
    ContactPresenter(LocalStore &store, qint64 uid, RequestSender sender);
    void handleMessage(const Protocol::MessageData &msg);
    void refresh();
    void refreshRequests();
    void reply(qint64 from, bool accept);
    void requestProfile(qint64 uid);
    Protocol::FriendInfo profile(qint64 uid) const;
    void settings(qint64 uid, const QString &remark, bool muted, bool blocked);
    void remove(qint64 uid);
    void updateSelf(const QString &name, const QString &account, const QString &signature,
                    const QString &avatar);
    void cacheAvatar(qint64 uid, const QString &avatar) { m_avatar_by_user[uid] = avatar; }
    QString avatar(qint64 uid) const { return m_avatar_by_user.value(uid); }
    bool online(qint64 uid) const { return m_online_by_user.value(uid); }
    const auto &friends() const { return m_friends; }
    QList<Protocol::FriendInfo> inviteCandidates() const;

    struct Panel {
        QList<Protocol::FriendInfo> friends;
        QList<ContactGroupItem> groups;
        QList<ContactFriendRequestItem> friendRequests;
        QList<ContactGroupRequestItem> groupRequests;
    };
    Panel panel(const GroupPresenter &groups) const;

signals:
    void storageError(const QString &reason);
    void changed();
    void listReady(const QList<Protocol::FriendInfo> &friends, const QSet<qint64> &added);
    void removed(qint64 uid, bool ok, const QString &error);
    void profileReady(const Protocol::FriendInfo &profile);
    void settingsSaved(const Protocol::FriendSettingsResult &result);
    void selfUpdated(const Protocol::ProfileUpdateResult &result);
    void presence(qint64 uid, bool online);
    void typing(qint64 uid, int type, qint64 peer, bool active);

private:
    FriendRepository &m_friendRepo;
    qint64 m_uid;
    RequestSender m_send;
    QHash<qint64, Protocol::FriendInfo> m_friends;
    QList<qint64> m_friend_order;
    QHash<qint64, Protocol::FriendRequestPush> m_pending_requests;
    QHash<qint64, QString> m_avatar_by_user;
    QHash<qint64, bool> m_online_by_user;
    QHash<qint64, QString> m_loading;
    bool m_loaded = false;
};
