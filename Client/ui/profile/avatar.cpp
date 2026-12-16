#include "avatar.h"

#include <QBuffer>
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

QPixmap Avatar::rawPixmap(const QString &name)
{
    return loadRaw(name);
}

QPixmap Avatar::pixmap(const QString &name, int size, const QString &fallback_text)
{
    return makeCircle(loadRaw(name), size, fallback_text);
}

QIcon Avatar::icon(const QString &name, int size, const QString &fallback_text)
{
    return QIcon(Avatar::pixmap(name, size, fallback_text));
}

QPixmap Avatar::circle(const QPixmap &source, int size, qreal devicePixelRatio)
{
    if (source.isNull())
        return {};
    auto result = makeCircle(source, qRound(size * devicePixelRatio), {});
    result.setDevicePixelRatio(devicePixelRatio);
    return result;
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
