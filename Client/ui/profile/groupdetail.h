#ifndef GROUPDETAIL_H
#define GROUPDETAIL_H

#include <QWidget>
#include <QString>
#include <QList>

#include "protocol.h"

class QLabel;
class QListWidget;
class QPushButton;
class QFrame;
class QResizeEvent;
class BaseProfile;

class EditableRow;

// 群聊详情页（仿微信）：成员头像格 + 末尾“+”邀请；下面是群昵称 / 我在本群的昵称
class GroupDetailWidget : public QWidget
{
    Q_OBJECT

public:
    explicit GroupDetailWidget(QWidget *parent = nullptr);

    // 打开详情时先调用：清掉上一个群的内容
    void setGroup(qint64 group_id, qint64 my_id);
    void setGroupInfo(const QString &name, qint64 owner_id, int member_count,
                      const QString &avatar = QString());
    void setGroupRemark(const QString &remark);
    QString groupRemark() const { return m_group_remark; }
    void setMembers(const QList<Protocol::GroupMemberInfo> &members);
    void setMemberPresence(qint64 user_id, bool online);
    void setMyNickname(const QString &nickname);

    // ---- 行内编辑：由 MainWindow 在提交/收到服务端结果时驱动 ----
    void beginGroupNameEdit();
    void endGroupNameEdit();
    bool isEditingGroupName() const;
    void setGroupNameError(const QString &message);
    void setGroupNameHint(const QString &message);

    void beginMyNicknameEdit();
    void endMyNicknameEdit();
    bool isEditingMyNickname() const;
    void setMyNicknameError(const QString &message);
    void setMyNicknameHint(const QString &message);

    // 详情页顶部的行内提示条（邀请结果、保存结果等），不弹窗
    void showStatus(const QString &text, bool error = false);

signals:    void backRequested();
    void groupTitleSubmitted(const QString &name);
    void groupAvatarSubmitted(const QString &avatar);
    void groupNameSubmitted(const QString &name);
    void myNicknameSubmitted(const QString &nickname);
    void inviteRequested();
    void memberClicked(qint64 user_id);
    // 群主触发时由 MainWindow 解释为“解散群聊”，普通成员为“退出群聊”
    void leaveRequested();

protected:
    void resizeEvent(QResizeEvent *event) override;
    QSize sizeHint() const override;

private:
    void rebuildGrid();
    void updateGridHeight();
    void updateTitleElide();
    void clearStatus();
    int columnCount() const;
    void applyTheme();
    void updateProfilePermissions();
    void updateLeaveButton();

private:
    qint64 m_group_id = 0;
    qint64 m_my_id = 0;
    qint64 m_owner_id = 0;
    QString m_group_name;
    QString m_group_remark;
    int m_member_count = 0;
    QString m_my_nickname;

    BaseProfile *m_profile = nullptr;
    QLabel *m_count = nullptr;
    QLabel *m_banner = nullptr;
    QWidget *m_content = nullptr;
    QWidget *m_member_card = nullptr;
    QWidget *m_rows_card = nullptr;
    QLabel *m_hint = nullptr;
    QFrame *m_separator = nullptr;
    QListWidget *m_grid = nullptr;
    EditableRow *m_name_row = nullptr;
    EditableRow *m_nick_row = nullptr;
    QPushButton *m_leave_button = nullptr;

    QList<Protocol::GroupMemberInfo> m_members;
    int m_banner_token = 0;
};

#endif // GROUPDETAIL_H
