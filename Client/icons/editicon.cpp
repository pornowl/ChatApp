#include "editicon.h"

#include <QEnterEvent>
#include <QFontMetricsF>
#include <QPainter>

EditIcon::EditIcon(QWidget *parent)
    : QPushButton(parent)
{
    setCursor(Qt::PointingHandCursor);   // 手型光标，提示可以点
    setFlat(true);
    setFixedSize(20, 20);                 // 默认尺寸，setLabelFont() 会按字号再调整
}

void EditIcon::setLabelFont(const QFont &font)
{
    // 图标尺寸跟随这一行 label 的字号：取字体的行高再缩小一点
    const qreal side = QFontMetricsF(font).height() * 0.85;
    const int px = qRound(side);
    setFixedSize(px, px);
    update();
}

void EditIcon::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);

    // 悬停 / 按下时用强调色提示可以点击
    QColor color("#888888");
    if (isDown())
        color = QColor("#3A7CA8");
    else if (underMouse())
        color = QColor("#5B9BD5");

    // 图标按 20x20 的坐标设计，再缩放到当前控件大小
    painter.scale(width() / 20.0, height() / 20.0);

    QPen pen(color, 1.8);
    pen.setCapStyle(Qt::RoundCap);
    pen.setJoinStyle(Qt::RoundJoin);
    painter.setPen(pen);
    painter.setBrush(Qt::NoBrush);

    // 铅笔主体
    QPolygonF pencil;
    pencil << QPointF(5, 15)
           << QPointF(6, 11)
           << QPointF(14, 3)
           << QPointF(17, 6)
           << QPointF(9, 14);

    painter.drawPolygon(pencil);

    // 铅笔笔尖
    painter.drawLine(QPointF(5, 15), QPointF(9, 14));

    // 铅笔顶部
    painter.drawLine(QPointF(14, 3), QPointF(17, 6));
}

void EditIcon::enterEvent(QEnterEvent *event)
{
    update();
    QPushButton::enterEvent(event);
}

void EditIcon::leaveEvent(QEvent *event)
{
    update();
    QPushButton::leaveEvent(event);
}
