#ifndef USERBASEINFOWIDGET_H
#define USERBASEINFOWIDGET_H

#include <QWidget>
#include <QPushButton>
#include <QLabel>
#include <QLineEdit>
#include <QHBoxLayout>
#include <QVBoxLayout>

#include "avatarbutton.h"
#include "icons/editicon.h"

// 通用基础资料卡：头像 / 昵称 / 账号，可切换只读或编辑。
// 个人资料弹窗使用编辑模式，好友/群资料卡可以复用只读模式。
class UserBaseInfoWidget : public QWidget
{
    Q_OBJECT
public:
    explicit UserBaseInfoWidget(QWidget *parent = nullptr);
    ~UserBaseInfoWidget() override;

    void setInfo(const QString &avatar, const QString &nickname, const QString &account);
    void setEditable(bool editable);
    bool isEditable() const { return m_editable; }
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
    struct EditableRow {
        QLabel *label = nullptr;
        QLineEdit *edit = nullptr;
        EditIcon *icon = nullptr;
    };

    QHBoxLayout *createRow(EditableRow &row, const QString &text,
                           int pixelSize, const QString &color);
    void startEditing(EditableRow &row);
    void finishEditing(EditableRow &row);

    AvatarButton *m_avatar = nullptr;
    EditableRow m_nickname;
    EditableRow m_account;

    bool m_editable = true;
    bool m_endingEdit = false;
};

#endif // USERBASEINFOWIDGET_H
