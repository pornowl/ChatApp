#ifndef WINDOWEFFECTS_H
#define WINDOWEFFECTS_H

class QWidget;

// 无边框窗口的 Windows DWM 圆角/阴影；其他平台为空实现。
class WindowEffects
{
public:
    static QWidget *createPopup(QWidget *parent);
    static void apply(QWidget *window, bool dark, bool round_corners = true);
};

#endif // WINDOWEFFECTS_H
