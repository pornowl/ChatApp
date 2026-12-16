#include "conversationlist.h"
#include "chatitem.h"
#include "ui/common/theme.h"

#include <QListWidget>
#include <QMenu>
#include <QScrollBar>

namespace
{
enum Role { RoleId = Qt::UserRole, RoleType, RoleName, RoleKey, RoleConversationLastTime };

// 会话列表项：记住最后一条消息的时间，供 QListWidget::sortItems 按时间排序。
class ConversationListItem : public QListWidgetItem
{
public:
    explicit ConversationListItem(qint64 last_time = 0)
    {
        setData(RoleConversationLastTime, last_time);
    }

    bool operator<(const QListWidgetItem &other) const override
    {
        const qint64 a = data(RoleConversationLastTime).toLongLong();
        const qint64 b = other.data(RoleConversationLastTime).toLongLong();
        if (a != b)
            return a < b;

        const int type_a = data(RoleType).toInt();
        const int type_b = other.data(RoleType).toInt();
        if (type_a != type_b)
            return type_a < type_b;
        return data(RoleId).toLongLong()
               < other.data(RoleId).toLongLong();
    }
};
}   // namespace

ConversationList::ConversationList(QListWidget *list) : QObject(list), m_list(list)
{
    list->clear();
    list->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(list, &QListWidget::customContextMenuRequested, this, &ConversationList::contextMenu);
    connect(list, &QListWidget::itemClicked, this, [this](QListWidgetItem *item) {
        if (!item || !(item->flags() & Qt::ItemIsEnabled))
            return;
        emit opened(item->data(RoleType).toInt(), item->data(RoleId).toLongLong(),
                    item->data(RoleName).toString());
    });
    auto refresh = [list] {
        list->verticalScrollBar()->setStyleSheet(AppTheme::instance().scrollBarStyle());
    };
    connect(&AppTheme::instance(), &AppTheme::modeChanged, this, refresh);
    refresh();
}

ChatItem *ConversationList::row(const QString &key) const
{
    auto *item = m_items.value(key);
    return item ? qobject_cast<ChatItem *>(m_list->itemWidget(item)) : nullptr;
}

void ConversationList::add(const QString &key, int type, qint64 id, const QString &display_title,
                           const QString &avatar_name)
{
    if (contains(key))
        return;
    auto *item = new ConversationListItem;
    item->setData(RoleKey, key);
    item->setData(RoleId, id);
    item->setData(RoleType, static_cast<int>(type));
    item->setData(RoleName, display_title);
    item->setSizeHint(QSize(0, 64));

    auto *widget = new ChatItem;
    widget->updateInfo(display_title, QStringLiteral("暂无消息"), QString());
    widget->setAvatar(avatar_name, display_title);
    widget->setAttribute(Qt::WA_TransparentForMouseEvents, true);

    m_list->insertItem(0, item);
    m_list->setItemWidget(item, widget);

    m_items.insert(key, item);
    m_list->sortItems(Qt::DescendingOrder);
}

void ConversationList::setPreview(const QString &key, const QString &text, const QString &time, qint64 ts)
{
    QListWidgetItem *item = m_items.value(key, nullptr);
    if (!item || m_list->row(item) < 0)
        return;

    if (auto *widget = qobject_cast<ChatItem *>(m_list->itemWidget(item)))
        widget->updateInfo(item->data(RoleName).toString(), text, time);

    item->setData(RoleConversationLastTime, ts);
    item->setToolTip(QString());
    m_list->sortItems(Qt::DescendingOrder);
}

void ConversationList::setName(const QString &key, const QString &name)
{
    auto *item = m_items.value(key);
    if (!item || item->data(RoleName).toString() == name)
        return;
    item->setData(RoleName, name);
    if (auto *widget = row(key))
        widget->setName(name);
}

void ConversationList::setAvatar(const QString &key, const QString &avatar, const QString &name)
{
    if (auto *widget = row(key))
        widget->setAvatar(avatar, name);
}

void ConversationList::setUnread(const QString &key, int count)
{
    if (auto *widget = row(key))
        widget->setUnread(count);
}

void ConversationList::select(const QString &key)
{
    if (auto *item = m_items.value(key)) {
        m_list->setCurrentItem(item);
        m_list->scrollToItem(item);
    }
}

void ConversationList::remove(const QString &key)
{
    delete m_items.take(key);
}

void ConversationList::contextMenu(const QPoint &pos)
{
    QListWidgetItem *item = m_list->itemAt(pos);
    if (!item)
        return;

    const qint64 id = item->data(RoleId).toLongLong();
    const int type = item->data(RoleType).toInt();
    const auto key = item->data(RoleKey).toString();
    // 仿微信：白底、无图标的小弹窗
    QMenu menu(m_list);
    const AppTheme &menu_theme = AppTheme::instance();
    menu.setStyleSheet(QStringLiteral(
        "QMenu { background:%1; border:1px solid %2; padding:4px; }"
        "QMenu::item { padding:7px 28px 7px 16px; color:%3; }"
        "QMenu::item:selected { background:%4; }")
        .arg(menu_theme.css(menu_theme.panelBg()),
             menu_theme.css(menu_theme.borderColor()),
             menu_theme.css(menu_theme.textPrimary()),
             menu_theme.css(menu_theme.hoverBg())));

    QAction *del = menu.addAction(QStringLiteral("删除消息"));

    QAction *chosen = menu.exec(m_list->mapToGlobal(pos));
    if (chosen == del)
        emit removalRequested(key, type, id);
}
