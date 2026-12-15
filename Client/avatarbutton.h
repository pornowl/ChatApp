#ifndef AVATARBUTTON_H
#define AVATARBUTTON_H

#include <QWidget>
#include <QEvent>
#include <QLabel>
#include <QPixmap>

#include "icons/cameraicon.h"

class AvatarButton : public QWidget
{
    Q_OBJECT
public:
    explicit AvatarButton(QWidget *parent = nullptr);
    ~AvatarButton();

    void setAvatarString(const QString &avatar, const QString &fallback = QString());
    QPixmap avatarPixmap() const { return m_pixmap; }
    void setAvatarSize(int size);
    void setEditable(bool editable);

protected:
    bool eventFilter(QObject *watch, QEvent *event) override;

private slots:
    void openAvatarEditor();

signals:
    // 头像被修改后发出，外部可以在这里做上传服务器的处理
    void avatarChanged(const QPixmap &pixmap);

private:
    QLabel *m_avatar;
    CameraIcon *m_camera_btn;

    QPixmap m_pixmap;               // 当前头像原图（未缩放）
    QString m_avatar_name;
    QString m_fallback;
    int m_size = 64;
    bool m_custom_avatar = false;
    bool m_editing = false;
    bool m_editable = true;

    void setEditing(bool editing);
    void setAvatar(const QPixmap &pixmap);
    void refreshDisplayPixmap();

};

#endif // AVATARBUTTON_H
