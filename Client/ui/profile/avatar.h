#ifndef AVATAR_H
#define AVATAR_H

#include <QPixmap>
#include <QIcon>
#include <QString>

// 头像支持内置资源名和用户上传的 PNG 数据。
namespace Avatar
{
// size 是目标直径（正方形），返回圆形裁切的头像
QPixmap pixmap(const QString &name, int size, const QString &fallback_text = QString(),
               qreal devicePixelRatio = 1.0);
QPixmap circle(const QPixmap &source, int size, qreal devicePixelRatio = 1.0);
QString encode(const QPixmap &source);
QPixmap rawPixmap(const QString &name);
QIcon icon(const QString &name, int size, const QString &fallback_text = QString(),
               qreal devicePixelRatio = 1.0);
}

#endif // AVATAR_H
