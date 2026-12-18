#pragma once

#include "requestsender.h"
#include "../store/localstore.h"
#include <QObject>
#include <QSet>
#include <QTimer>

class GroupPresenter : public QObject
{
    Q_OBJECT
public:
    GroupPresenter(LocalStore &store, qint64 uid, RequestSender send);
    void handleMessage(const Protocol::MessageData &msg);
    void refresh(bool reconnect = false);
    void refreshRequests();
    void reply(qint64 group, qint64 from, bool accept);
    void requestProfile(qint64 id);
    void prepareConversation(qint64 id);
    void create(const QString &name, const QString &avatar);
    void rename(qint64 id, const QString &name, const QString &avatar);
    void leave(qint64 id);
    void dissolve(qint64 id);
    void transfer(qint64 id, qint64 member);
    void removeMember(qint64 id, qint64 member);
    bool setRemark(qint64 id, const QString &remark);
    void setNickname(qint64 id, const QString &nickname, const QString &fallback,
                     const QHash<qint64, Protocol::GroupMemberInfo> &members);
    void invite(qint64 id, const QList<qint64> &users, const QString &nickname);
    bool canInvite(qint64 id);
    bool inviting() const { return !m_invites.isEmpty(); }
    const auto &order() const { return m_order; }
    const auto &requests() const { return m_requests; }
    Protocol::GroupInfo info(qint64 id) const { return m_groups.value(id); }
    QString name(qint64 id, const QString &fallback = {}) const;
    QString avatar(qint64 id) const { return info(id).avatar; }
    QString remark(qint64 id) const { return m_remarks.value(id); }
    QString displayName(qint64 id) const;
    QString nickname(qint64 id, const QString &fallback = {}) const;

signals:
    void storageError(const QString &reason);
    void changed();
    void listReady(const QList<Protocol::GroupInfo> &groups);
    void created(const Protocol::GroupCreateResult &result);
    void membersReady(const Protocol::GroupMemberListResult &result);
    void departed(qint64 group, bool dissolved);
    void status(qint64 group, const QString &message, bool error);
    void notice(const QString &message);
    void infoChanged(qint64 group);
    void nicknameError(qint64 group, const QString &error);
    void nicknameSaved(qint64 group, const QString &name);
    void nicknameSaving(qint64 group);

private:
    void clearMembership(qint64 id);
    void forget(qint64 id, bool dissolved);
    void finishInvites();
    GroupRepository &m_groupRepo;
    qint64 m_uid;
    RequestSender m_send;
    QList<qint64> m_order;
    QHash<qint64, Protocol::GroupInfo> m_groups;
    QHash<qint64, QString> m_remarks, m_nicknames, m_loading;
    QHash<QString, Protocol::GroupRequestPush> m_requests;
    bool m_synced = false;
    QTimer m_inviteTimer;
    QSet<QString> m_invites;
    qint64 m_inviteGroup = 0;
    int m_ok = 0, m_added = 0;
    QStringList m_errors;
};
