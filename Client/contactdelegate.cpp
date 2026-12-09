#include "contactdelegate.h"
#include "contactmodel.h"
#include "avatar.h"
#include "theme.h"

#include <QPainter>
#include <QFontMetrics>

ContactDelegate::ContactDelegate(QObject *parent)
    : QStyledItemDelegate(parent)
{
}

QSize ContactDelegate::sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const
{
    return QSize(0, 60);
}

void ContactDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option,
                            const QModelIndex &index) const
{
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);

    const AppTheme &t = AppTheme::instance();
    const QRect r = option.rect;
    const bool selected = option.state & QStyle::State_Selected;
    const bool hovered = option.state & QStyle::State_MouseOver;
    const bool request = index.data(ContactModel::RequestRole).toBool();
    const bool empty = index.data(ContactModel::EmptyRole).toBool();
    const bool online = index.data(ContactModel::OnlineRole).toBool();
    const int badge = index.data(ContactModel::BadgeRole).toInt();

    if (selected)
        painter->fillRect(r, t.accent().lighter(190));
    else if (hovered)
        painter->fillRect(r, t.hoverBg());

    // 相邻项细线
    painter->setPen(t.borderColor());
    painter->drawLine(r.left() + 8, r.bottom(), r.right() - 8, r.bottom());

    if (empty)
    {
        painter->setPen(t.mutedText());
        QFont f = option.font;
        f.setPointSizeF(qMax(9.5, f.pointSizeF()));
        painter->setFont(f);
        painter->drawText(r.adjusted(12, 0, -12, 0), Qt::AlignLeft | Qt::AlignVCenter,
                          index.data(ContactModel::NameRole).toString());
        painter->restore();
        return;
    }

    const int avatar_size = 36;
    const QRect avatar_rect(r.left() + 8, r.top() + (r.height() - avatar_size) / 2,
                            avatar_size, avatar_size);
    const QString name = index.data(ContactModel::NameRole).toString();
    const QString avatar = index.data(ContactModel::AvatarRole).toString();
    painter->drawPixmap(avatar_rect, Avatar::pixmap(avatar, avatar_size, name));

    int left = avatar_rect.right() + 10;
    int right = r.right() - 10;

    if (!request && !empty)
    {
        const int dot = 5;
        painter->setPen(Qt::NoPen);
        painter->setBrush(online ? t.success() : t.mutedText());
        painter->drawEllipse(QPointF(avatar_rect.right() - 2, avatar_rect.top() + 2), dot, dot);
    }

    QFont name_font = option.font;
    name_font.setBold(true);
    name_font.setPointSizeF(qMax(9.5, name_font.pointSizeF()));
    painter->setFont(name_font);
    painter->setPen(t.textPrimary());

    const int name_top = r.top() + 10;
    const int name_height = 22;
    painter->drawText(QRect(left, name_top, right - left - (badge > 0 ? 30 : 0), name_height),
                      Qt::AlignLeft | Qt::AlignVCenter, name);

    QFont sub_font = option.font;
    sub_font.setPointSizeF(qMax(8.5, sub_font.pointSizeF() - 1));
    painter->setFont(sub_font);
    painter->setPen(t.textSecondary());
    const QString subtitle = index.data(ContactModel::SubtitleRole).toString();
    painter->drawText(QRect(left, name_top + name_height - 2, right - left, 18),
                      Qt::AlignLeft | Qt::AlignVCenter,
                      QFontMetrics(sub_font).elidedText(subtitle, Qt::ElideRight, right - left));

    if (badge > 0)
    {
        const QString text = badge > 99 ? QStringLiteral("99+") : QString::number(badge);
        QFont bf = option.font;
        bf.setPointSizeF(8.0);
        bf.setBold(true);
        painter->setFont(bf);
        const int w = qMax(18, QFontMetrics(bf).horizontalAdvance(text) + 10);
        const QRect br(right - w, r.center().y() - 9, w, 18);
        painter->setPen(Qt::NoPen);
        painter->setBrush(QColor(0xe5, 0x48, 0x4d));
        painter->drawRoundedRect(br, 9, 9);
        painter->setPen(Qt::white);
        painter->drawText(br, Qt::AlignCenter, text);
    }

    painter->restore();
}
