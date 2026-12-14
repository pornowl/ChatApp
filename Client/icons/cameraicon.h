#ifndef CAMERAICON_H
#define CAMERAICON_H

#include <QPushButton>

// 相机图标按钮：圆形半透明深色底 + QPainter 画的相机图标。
// 继承 QPushButton，点击时直接使用 QPushButton 自带的 clicked() 信号。
class CameraIcon : public QPushButton
{
    Q_OBJECT

public:
    explicit CameraIcon(QWidget *parent = nullptr);

protected:
    void paintEvent(QPaintEvent *event) override;
    void enterEvent(QEnterEvent *event) override;
    void leaveEvent(QEvent *event) override;
};

#endif
