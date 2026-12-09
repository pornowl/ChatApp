#ifndef PLUSBUTTON_H
#define PLUSBUTTON_H

#include <QPushButton>

class QEnterEvent;

// 圆形的“+”按钮，用 QPainter 绘制，避免字体加号大小/基线不稳定。
class PlusButton : public QPushButton
{
public:
    explicit PlusButton(QWidget *parent = nullptr);

protected:
    void paintEvent(QPaintEvent *event) override;
    void enterEvent(QEnterEvent *event) override;
    void leaveEvent(QEvent *event) override;
};

#endif // PLUSBUTTON_H
