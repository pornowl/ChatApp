#ifndef CONTACTSPANEL_H
#define CONTACTSPANEL_H

#include <QScrollArea>
#include <QList>
#include <QSet>
#include <QString>

#include "protocol.h"

class CollapsibleSection;
class QVBoxLayout;

struct ContactGroupItem
{
    qint64 id = 0;
    QString name;       // 备注名优先
    QString avatar;
};

struct ContactFriendRequestItem
{
    qint64 from_id = 0;
    QString account;
    QString nickname;
    QString message;
    QString avatar;
};

struct ContactGroupRequestItem
{
    qint64 group_id = 0;
    qint64 from_id = 0;
    QString group_name;
    QString account;
    QString nickname;
    QString message;
    QString avatar;
};

// 通信录：申请列表（好友申请 / 入群申请）、群聊、我的好友三个折叠区。
class ContactsPanel : public QScrollArea
{
    Q_OBJECT

public:
    explicit ContactsPanel(QWidget *parent = nullptr);

    void setFriends(const QList<Protocol::FriendInfo> &friends);
    void setGroups(const QList<ContactGroupItem> &groups);
    void setFriendRequests(const QList<ContactFriendRequestItem> &requests);
    void setGroupRequests(const QList<ContactGroupRequestItem> &requests);
    void applyTheme();

signals:
    void friendActivated(qint64 uid);
    void groupActivated(qint64 group_id);
    void friendRequestReplied(qint64 from_id, bool accept);
    void groupRequestReplied(qint64 group_id, qint64 from_id, bool accept);
    void friendRequestsRefreshRequested();
    void groupRequestsRefreshRequested();

private:
    CollapsibleSection *m_applications = nullptr;
    CollapsibleSection *m_friend_requests = nullptr;
    CollapsibleSection *m_group_requests = nullptr;
    CollapsibleSection *m_groups = nullptr;
    CollapsibleSection *m_friends = nullptr;

    // 展开状态在列表刷新后保留
    QSet<qint64> m_expanded_friend_requests;
    QSet<QString> m_expanded_group_requests;

    QWidget *m_content = nullptr;
    QVBoxLayout *m_root_layout = nullptr;
};

#endif // CONTACTSPANEL_H
