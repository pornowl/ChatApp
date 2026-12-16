#pragma once

#include <QPixmap>

namespace Avatar {
// 取消选择或裁剪时返回空图，调用方保留原头像。
QPixmap choose(QWidget *parent, const QString &title);
}
