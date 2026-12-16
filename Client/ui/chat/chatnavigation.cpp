#include "chatnavigation.h"
#include "icons/navicons.h"
#include "ui/common/theme.h"
#include <QPushButton>

ChatNavigation::ChatNavigation(QPushButton *chat, QPushButton *contacts, QPushButton *settings,
                               QPushButton *avatar, QWidget *parent)
    : QButtonGroup(parent), m_chat(chat), m_contacts(contacts), m_settings(settings), m_avatar(avatar)
{
    chat->setCheckable(true);
    contacts->setCheckable(true);
    addButton(chat, 0);
    addButton(contacts, 1);
    chat->setChecked(true);
    connect(this, &QButtonGroup::idToggled, this, [this](int, bool checked) {
        if (checked)
            applyIcons();
    });
    connect(&AppTheme::instance(), &AppTheme::modeChanged, this, &ChatNavigation::applyIcons);
    applyIcons();
}

void ChatNavigation::applyIcons()
{
    const AppTheme &t = AppTheme::instance();
    const QColor color = t.textSecondary();
    const QColor selected_color = t.success();

    const QString nav_style = QStringLiteral(
        "QPushButton { border:none; background:transparent; }"
        "QPushButton:hover { background:%1; border-radius:8px; }"
        "QPushButton:checked { background:transparent; }")
        .arg(t.css(t.hoverBg()));

    const QList<QPushButton *> nav_buttons = {
        m_chat, m_contacts, m_settings
    };
    for (QPushButton *b : nav_buttons)
    {
        if (!b)
            continue;
        b->setText(QString());
        b->setMinimumSize(48, 48);
        b->setMaximumSize(48, 48);
        b->setIconSize(QSize(26, 26));
        b->setStyleSheet(nav_style);
    }

    auto set_nav_icon = [&](QPushButton *b, const QIcon &icon)
    {
        const QIcon::Mode mode = b->isChecked() ? QIcon::Selected : QIcon::Normal;
        b->setIcon(QIcon(icon.pixmap(48, 48, mode)));
        b->update();
    };

    set_nav_icon(m_chat, NavIcons::chat(color, selected_color));
    m_chat->setToolTip(QStringLiteral("聊天"));
    set_nav_icon(m_contacts, NavIcons::contacts(color, selected_color));
    m_contacts->setToolTip(QStringLiteral("通讯录"));

    m_avatar->setMinimumSize(48, 48);
    m_avatar->setMaximumSize(48, 48);
    m_avatar->setIconSize(QSize(42, 42));
    m_avatar->setStyleSheet(QStringLiteral(
        "QPushButton { border:none; background:transparent; border-radius:8px; }"
        "QPushButton:hover { background:%1; }").arg(t.css(t.hoverBg())));

    set_nav_icon(m_settings, NavIcons::settings(color, selected_color));
    m_settings->setToolTip(QStringLiteral("设置"));
}
