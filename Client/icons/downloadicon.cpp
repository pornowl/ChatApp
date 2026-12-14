#include "downloadicon.h"
#include <QPainter>
#include <QPainterPath>

DownloadIcon::DownloadIcon(QWidget *parent)
    : QPushButton(parent)
{
    setFixedSize(36, 36);

    // 去掉 QPushButton 默认边框和背景
    setFlat(true);
    setCursor(Qt::PointingHandCursor);
    setStyleSheet(R"(
        QPushButton {
            background: transparent;
            border: none;
            border-radius: 6px;
        }
        QPushButton:hover {
            background-color: #E2E8F0;
        }
        QPushButton:pressed {
            background-color: #CBD5E1;
        }
    )");
}

void DownloadIcon::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);

    // 先绘制 QPushButton 自身的背景、悬停和按下效果
    QPushButton::paintEvent(event);

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);

    QPen pen(QColor("#64748B"), 2.2);
    pen.setCapStyle(Qt::RoundCap);
    pen.setJoinStyle(Qt::RoundJoin);

    painter.setPen(pen);
    painter.setBrush(Qt::NoBrush);

    QPainterPath arrow;
    arrow.moveTo(18, 6);
    arrow.lineTo(18, 23);
    arrow.moveTo(11, 16);
    arrow.lineTo(18, 23);
    arrow.lineTo(25, 16);

    painter.drawPath(arrow);
    painter.drawLine(8, 28, 28, 28);
}