#ifndef CREATEGROUPDIALOG_H
#define CREATEGROUPDIALOG_H

#include "ui/common/appdialog.h"
#include <QString>

class QLabel;
class QLineEdit;
class QPushButton;
class CameraIcon;

// 创建群聊：群头像 + 群名称。
class CreateGroupDialog : public AppDialog
{
    Q_OBJECT

public:
    explicit CreateGroupDialog(QWidget *parent = nullptr);

    QString groupName() const;
    QString avatarData() const { return m_avatarData; }

private:
    void applyContentTheme() override;
    void chooseAvatar();
    void updateCreateEnabled();
    void setStatus(const QString &text, bool error = false);

    QLabel *m_preview = nullptr;
    QLabel *m_name_label = nullptr;
    CameraIcon *m_camera = nullptr;
    QLineEdit *m_name = nullptr;
    QPushButton *m_create = nullptr;
    QLabel *m_status = nullptr;
    QString m_avatarData;
};

#endif // CREATEGROUPDIALOG_H
