#include "navicons.h"

#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <cmath>

namespace
{
constexpr int kSize = 48;

void prepare(QPainter &p, const QColor &color, const QColor &selected)
{
    p.setRenderHint(QPainter::Antialiasing, true);
    const bool filled = selected.isValid();
    const QColor draw = filled ? selected : color;
    QPen pen(draw, filled ? 2.0 : 3.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    p.setPen(pen);
    p.setBrush(filled ? QBrush(draw) : QBrush(Qt::NoBrush));
}

QIcon makeIcon(const QColor &color, const QColor &selected,
               void (*draw)(QPainter &))
{
    QPixmap normal(kSize, kSize);
    normal.fill(Qt::transparent);
    QPainter p1(&normal);
    prepare(p1, color, QColor());
    draw(p1);
    p1.end();

    QIcon icon(normal);
    if (selected.isValid())
    {
        QPixmap active(kSize, kSize);
        active.fill(Qt::transparent);
        QPainter p2(&active);
        prepare(p2, color, selected);
        draw(p2);
        p2.end();
        icon.addPixmap(active, QIcon::Selected);
        icon.addPixmap(active, QIcon::Active);
    }
    return icon;
}
}   // namespace

QIcon NavIcons::chat(const QColor &color, const QColor &selected)
{
    return makeIcon(color, selected, [](QPainter &p)
    {
        p.drawRoundedRect(QRectF(7, 9, 34, 24), 7, 7);

        // 三个点让“填充后的气泡”仍然能看出是聊天图标
        const QColor dots = (p.brush().style() == Qt::NoBrush) ? p.pen().color() : Qt::white;
        p.setPen(Qt::NoPen);
        p.setBrush(dots);
        for (int i = 0; i < 3; ++i)
            p.drawEllipse(QPointF(16 + i * 8, 21), 1.8, 1.8);
    });
}

QIcon NavIcons::contacts(const QColor &color, const QColor &selected)
{
    return makeIcon(color, selected, [](QPainter &p)
    {
        p.drawEllipse(QRectF(17, 9, 14, 14));
        p.drawArc(QRectF(11, 23, 26, 20), 20 * 16, 140 * 16);
        p.drawEllipse(QRectF(8, 15, 9, 9));
        p.drawArc(QRectF(3, 26, 16, 15), 30 * 16, 120 * 16);
    });
}

QIcon NavIcons::settings(const QColor &color, const QColor &selected)
{
    return makeIcon(color, selected, [](QPainter &p)
    {
        p.drawEllipse(QRectF(17, 17, 14, 14));
        p.drawEllipse(QRectF(21, 21, 6, 6));
        for (int i = 0; i < 8; ++i)
        {
            constexpr double pi = 3.14159265358979323846;
            const double a = i * pi / 4.0;
            const QPointF inner(24 + std::cos(a) * 13, 24 + std::sin(a) * 13);
            const QPointF outer(24 + std::cos(a) * 18, 24 + std::sin(a) * 18);
            p.drawLine(inner, outer);
        }
    });
}

QIcon NavIcons::system(const QColor &color, const QColor &selected)
{
    return makeIcon(color, selected, [](QPainter &p)
    {
        QPainterPath path;
        path.moveTo(15, 34);
        path.cubicTo(19, 29, 19, 23, 24, 23);
        path.cubicTo(29, 23, 29, 29, 33, 34);
        path.closeSubpath();
        p.drawPath(path);
        p.drawLine(QPointF(22, 38), QPointF(26, 38));
        p.drawLine(QPointF(24, 12), QPointF(24, 16));
    });
}
