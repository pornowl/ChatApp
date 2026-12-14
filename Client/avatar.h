#ifndef AVATAR_H
#define AVATAR_H

#include <QPixmap>
#include <QIcon>
#include <QString>

// 头像工具：服务端只存文件名（如 "03.png"），图片随客户端打包在 qrc 里。
namespace Avatar
{
// size 是目标直径（正方形），返回圆形裁切的头像
QPixmap pixmap(const QString &name, int size, const QString &fallback_text = QString());
QPixmap rawPixmap(const QString &name);
QIcon icon(const QString &name, int size, const QString &fallback_text = QString());
}

#endif // AVATAR_H
