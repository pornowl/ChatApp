#include "avatar.h"

#include <QPainter>
#include <QPainterPath>
#include <QColor>
#include <QFont>

namespace
{
QPixmap loadRaw(const QString &name)
{
    if (name.isEmpty())
        return QPixmap();

    return QPixmap(QStringLiteral(":/avatars/") + name);
}

QPixmap makeCircle(const QPixmap &src, int size, const QString &fallback_text)
{
    QPixmap out(size, size);
    out.fill(Qt::transparent);

    QPainter painter(&out);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);

    QPainterPath clip;
    clip.addEllipse(0, 0, size, size);
    painter.setClipPath(clip);

    if (!src.isNull())
    {
        // 等比放大铺满，再居中裁切
        const QPixmap scaled = src.scaled(size, size, Qt::KeepAspectRatioByExpanding,
                                          Qt::SmoothTransformation);
        painter.drawPixmap((size - scaled.width()) / 2, (size - scaled.height()) / 2, scaled);
    }
    else
    {
        // 没有图就用底色 + 首字兜底
        painter.fillRect(0, 0, size, size, QColor(0xcf, 0xd8, 0xe3));
        painter.setPen(QColor(0x44, 0x55, 0x66));

        QFont f = painter.font();
        f.setPixelSize(qMax(10, size / 2));
        painter.setFont(f);
        painter.drawText(QRect(0, 0, size, size), Qt::AlignCenter, fallback_text.left(1));
    }

    return out;
}
}   // namespace

QPixmap Avatar::pixmap(const QString &name, int size, const QString &fallback_text)
{
    return makeCircle(loadRaw(name), size, fallback_text);
}

QIcon Avatar::icon(const QString &name, int size, const QString &fallback_text)
{
    return QIcon(Avatar::pixmap(name, size, fallback_text));
}
