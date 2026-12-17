#include "avatar.h"

#include <QBuffer>
#include <QPainter>
#include <QBrush>
#include <QColor>
#include <QFont>

namespace
{
QPixmap loadRaw(const QString &name)
{
    if (name.isEmpty())
        return QPixmap();

    if (name.startsWith(QStringLiteral("data:image/")))
    {
        const int comma = name.indexOf(QLatin1Char(','));
        if (comma < 0)
            return QPixmap();
        const QByteArray bytes = QByteArray::fromBase64(name.mid(comma + 1).toLatin1());
        QPixmap pm;
        if (pm.loadFromData(bytes))
            return pm;
        return QPixmap();
    }

    if (name.startsWith(QStringLiteral("base64:")))
    {
        QPixmap pm;
        if (pm.loadFromData(QByteArray::fromBase64(name.mid(7).toLatin1())))
            return pm;
        return QPixmap();
    }

    return QPixmap(QStringLiteral(":/avatars/") + name);
}

QPixmap makeCircle(const QPixmap &src, int size, const QString &fallbackText, qreal ratio)
{
    const int pixels = qRound(size * ratio);
    if (pixels <= 0)
        return {};

    QPixmap out(pixels, pixels);
    out.fill(Qt::transparent);
    QPainter painter(&out);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    if (src.isNull())
        painter.setBrush(QColor(0xcf, 0xd8, 0xe3));
    else
    {
        // 在物理像素下居中裁切，用画刷直接绘制圆形，保留边缘的半透明像素。
        const int side = qMin(src.width(), src.height());
        auto texture = src.copy((src.width() - side) / 2, (src.height() - side) / 2, side, side)
                           .scaled(pixels, pixels, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        texture.setDevicePixelRatio(1);
        painter.setBrush(QBrush(texture));
    }
    painter.drawEllipse(QRectF(0, 0, pixels, pixels));
    if (src.isNull())
    {
        painter.setPen(QColor(0x44, 0x55, 0x66));
        auto font = painter.font();
        font.setPixelSize(qRound(qMax(10, size / 2) * ratio));
        painter.setFont(font);
        painter.drawText(out.rect(), Qt::AlignCenter, fallbackText.left(1));
    }
    painter.end();
    out.setDevicePixelRatio(ratio);
    return out;
}
}   // namespace

QPixmap Avatar::rawPixmap(const QString &name)
{
    return loadRaw(name);
}

QPixmap Avatar::pixmap(const QString &name, int size, const QString &fallback_text, qreal devicePixelRatio)
{
    return makeCircle(loadRaw(name), size, fallback_text, devicePixelRatio);
}

QIcon Avatar::icon(const QString &name, int size, const QString &fallback_text, qreal devicePixelRatio)
{
    return QIcon(Avatar::pixmap(name, size, fallback_text, devicePixelRatio));
}

QPixmap Avatar::circle(const QPixmap &source, int size, qreal devicePixelRatio)
{
    if (source.isNull())
        return {};
    return makeCircle(source, size, {}, devicePixelRatio);
}

QString Avatar::encode(const QPixmap &source)
{
    if (source.isNull())
        return {};
    const auto scaled = source.scaled(128, 128, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    QByteArray bytes;
    QBuffer buffer(&bytes);
    if (!buffer.open(QIODevice::WriteOnly) || !scaled.save(&buffer, "PNG"))
        return {};
    return QStringLiteral("data:image/png;base64,") + QString::fromLatin1(bytes.toBase64());
}
