#ifndef NAVICONS_H
#define NAVICONS_H

#include <QColor>
#include <QIcon>

// 导航栏使用代码绘制的线性图标；selected 非空时生成绿色填充版本。
namespace NavIcons
{
QIcon chat(const QColor &color, const QColor &selected = QColor());
QIcon contacts(const QColor &color, const QColor &selected = QColor());
QIcon settings(const QColor &color, const QColor &selected = QColor());
QIcon system(const QColor &color, const QColor &selected = QColor());
}

#endif // NAVICONS_H
