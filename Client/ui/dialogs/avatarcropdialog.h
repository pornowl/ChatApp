#ifndef AVATARCROPDIALOG_H
#define AVATARCROPDIALOG_H

#include <QDialog>
#include <QImage>
#include <QPointF>
#include <QPixmap>
#include <QWidget>

// 裁剪视图：图片可以拖动、滚轮缩放，裁剪框固定为整个控件（正方形）
class AvatarCropView : public QWidget
{
    Q_OBJECT

public:
    explicit AvatarCropView(const QImage &image, QWidget *parent = nullptr);

    // 按裁剪框当前显示的内容，输出 size x size 的正方形图片
    QImage croppedImage(int size) const;

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;

private:
    double scale() const;   // 1 个图像像素对应多少控件像素
    void clampCenter();     // 保证裁剪框不出图片边界

    QImage m_image;
    double m_cover_scale = 1.0;   // 图片短边刚好铺满裁剪框时的比例
    double m_zoom = 1.0;          // 用户缩放倍数
    QPointF m_center;             // 裁剪框中心对应的图像坐标

    QPointF m_drag_pos;           // 按下时的鼠标位置
    QPointF m_drag_center;        // 按下时的 m_center
    bool m_dragging = false;
};

// 头像裁剪窗口：选择图片后弹出，确定后返回裁剪结果
class AvatarCropDialog : public QDialog
{
    Q_OBJECT

public:
    explicit AvatarCropDialog(const QImage &image, QWidget *parent = nullptr);

    QImage croppedImage(int size = 64) const;
    QPixmap croppedPixmap(int size = 64) const;

private:
    AvatarCropView *m_view = nullptr;
};

#endif // AVATARCROPDIALOG_H
