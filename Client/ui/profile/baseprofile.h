#ifndef BASEPROFILE_H
#define BASEPROFILE_H

#include <QWidget>
#include <QPushButton>
#include <QLabel>
#include <QLineEdit>
#include <QHBoxLayout>
#include <QVBoxLayout>

#include "avatarbutton.h"
#include "icons/editicon.h"

class ElidedLabel;

// 通用资料卡第一项：头像 + 主信息（昵称/群名）+ 次信息（账号/群号）。
// 通过 setPermissions 控制头像、主信息、次信息分别是否可编辑；
// 不可编辑的字段不显示编辑图标。
class BaseProfile : public QWidget
{
    Q_OBJECT
public:
    explicit BaseProfile(QWidget *parent = nullptr);
    ~BaseProfile() override;

    void setInfo(const QString &avatar, const QString &nickname, const QString &account);
    void setEditable(bool editable);
    void setPermissions(bool avatarEditable, bool nicknameEditable, bool accountEditable);
    void setEditMaxLengths(int nicknameMaxLength, int accountMaxLength);
    // 通信录好友列表使用约 60% 高度的紧凑尺寸
    void setCompact(bool compact);
    bool isEditable() const;
    void commitEditing();
    QString nickname() const;
    QString account() const;
    AvatarButton *avatarButton() const { return m_avatar; }
    void applyTheme();

signals:
    void nicknameChanged(const QString &nickname);
    void accountChanged(const QString &account);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    struct ProfileField {
        ElidedLabel *label = nullptr;
        QLineEdit *edit = nullptr;
        EditIcon *icon = nullptr;
    };

    QHBoxLayout *createRow(ProfileField &row, const QString &text,
                           int pixelSize, const QString &color);
    void applyMetrics();
    void startEditing(ProfileField &row);
    void finishEditing(ProfileField &row);
    bool rowEditable(const ProfileField &row) const;

    AvatarButton *m_avatar = nullptr;
    ProfileField m_nickname;
    ProfileField m_account;
    QHBoxLayout *m_main_layout = nullptr;
    QVBoxLayout *m_info_layout = nullptr;

    bool m_compact = false;
    bool m_avatarEditable = true;
    bool m_nicknameEditable = true;
    bool m_accountEditable = true;
    bool m_endingEdit = false;
};

#endif // BASEPROFILE_H
