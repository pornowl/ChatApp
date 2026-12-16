#include "plusbutton.h"
#include "ui/common/theme.h"

#include <QEnterEvent>
#include <QPainter>

PlusButton::PlusButton(QWidget *parent)
    : QPushButton(parent)
{
    setFixedSize(30, 30);
    setCursor(Qt::PointingHandCursor);
    setAttribute(Qt::WA_Hover, true);

    connect(&AppTheme::instance(), &AppTheme::modeChanged, this, [this](AppTheme::Mode)
    {
        update();
    });
}

void PlusButton::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const AppTheme &t = AppTheme::instance();
    const bool hover = underMouse() && isEnabled();
    const bool pressed = isDown();

    const QRectF circle = QRectF(rect()).adjusted(1.5, 1.5, -1.5, -1.5);
    const QColor border = pressed ? t.accent().darker(115)
                                  : (hover ? t.accent() : t.borderColor());
    const QColor fill = pressed ? t.accent().lighter(185)
                                : (hover ? t.hoverBg() : t.cardBg());
    const QColor plus = pressed ? t.accent().darker(125)
                                : (hover ? t.accent() : t.textSecondary());

    painter.setPen(QPen(border, 1.4));
    painter.setBrush(fill);
    painter.drawEllipse(circle);

    painter.setPen(QPen(plus, 2.0, Qt::SolidLine, Qt::RoundCap));
    const qreal cx = width() / 2.0;
    const qreal cy = height() / 2.0;
    const qreal arm = 5.0;
    painter.drawLine(QPointF(cx - arm, cy), QPointF(cx + arm, cy));
    painter.drawLine(QPointF(cx, cy - arm), QPointF(cx, cy + arm));
}

void PlusButton::enterEvent(QEnterEvent *event)
{
    QPushButton::enterEvent(event);
    update();
}

void PlusButton::leaveEvent(QEvent *event)
{
    QPushButton::leaveEvent(event);
    update();
}
