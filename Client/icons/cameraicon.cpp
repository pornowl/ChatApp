#include "cameraicon.h"

#include <QEnterEvent>
#include <QPainter>
#include <QPainterPath>

namespace {

// 用 QPainter 画一个相机图标（矢量绘制，放大也不糊），不依赖任何图片资源。
// rect 是图标占用的正方形区域，颜色由调用方决定。
void paintCameraIcon(QPainter *painter, const QRectF &rect, const QColor &color)
{
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);

    // 在 0~1 的坐标系里设计图标，再整体缩放到实际大小
    painter->translate(rect.topLeft());
    painter->scale(rect.width(), rect.height());

    // 线条用的画笔：圆头、圆角
    painter->setPen(QPen(color, 0.055, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter->setBrush(Qt::NoBrush);

    // 相机机身
    painter->drawRoundedRect(QRectF(0.10, 0.32, 0.80, 0.50), 0.10, 0.10);

    // 顶部的取景器凸起
    QPainterPath viewfinder;
    viewfinder.moveTo(0.33, 0.32);
    viewfinder.lineTo(0.39, 0.19);
    viewfinder.lineTo(0.61, 0.19);
    viewfinder.lineTo(0.67, 0.32);
    painter->drawPath(viewfinder);

    // 镜头
    painter->drawEllipse(QPointF(0.50, 0.57), 0.15, 0.15);

    // 闪光灯小圆点
    painter->setPen(Qt::NoPen);
    painter->setBrush(color);
    painter->drawEllipse(QPointF(0.75, 0.43), 0.032, 0.032);

    painter->restore();
}

} // namespace

CameraIcon::CameraIcon(QWidget *parent)
    : QPushButton(parent)
{
    setCursor(Qt::PointingHandCursor);
    setFlat(true);
}

void CameraIcon::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);

    // 圆形半透明深色底（以前是样式表做的，现在和图标一起画），按下 / 悬停时深一点
    QColor background(0, 0, 0, 130);
    if (isDown())
        background.setAlpha(170);
    else if (underMouse())
        background.setAlpha(150);

    painter.setPen(Qt::NoPen);
    painter.setBrush(background);
    painter.drawEllipse(rect());

    // 相机图标：以 64x64 按钮上 28x28 的图标为基准，随控件大小等比缩放
    const qreal side = qMin(width(), height()) * (28.0 / 64.0);
    const QRectF iconRect((width() - side) / 2.0, (height() - side) / 2.0, side, side);
    paintCameraIcon(&painter, iconRect, QColor(255, 255, 255, 235));
}

void CameraIcon::enterEvent(QEnterEvent *event)
{
    update();
    QPushButton::enterEvent(event);
}

void CameraIcon::leaveEvent(QEvent *event)
{
    update();
    QPushButton::leaveEvent(event);
}
