#pragma once

#include <QObject>
#include <QHash>
#include "protocol.h"
#include "selfinfo.h"

class ContactPresenter;
class GroupPresenter;
class DetailWindow;
class FriendDetailWidget;
class GroupDetailWidget;

class DetailPageController : public QObject
{
    Q_OBJECT
public:
    DetailPageController(QWidget *anchor, QWidget *input, const SelfInfo &self,
                         ContactPresenter &contacts, GroupPresenter &groups);
    void openFriend(qint64 id, const QString &fallback);
    void openGroup(qint64 id, const QString &fallback);
    void dismiss();
    void applyTheme();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void returnToChat();
    void bindContacts();
    void bindGroups();
    void onDeleteFriend(qint64 uid);
    void onLeaveGroup();
    void showGroupMemberInfo(qint64 user_id);
    void onGroupNameSubmitted(const QString &name);
    void onMyNicknameSubmitted(const QString &nickname);
    void inviteFriendsToGroup();

    QWidget *m_anchor;
    QWidget *m_input;
    QWidget *m_host;
    const SelfInfo &m_my_info;
    ContactPresenter &m_contacts;
    GroupPresenter &m_groups;
    DetailWindow *m_detail_window;
    GroupDetailWidget *m_group_detail;
    FriendDetailWidget *m_friend_detail;
    qint64 m_detail_group_id = 0;
    qint64 m_detail_friend_id = 0;
    QHash<qint64, Protocol::GroupMemberInfo> m_group_members;
};
