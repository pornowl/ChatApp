#pragma once

#include <QButtonGroup>

class QPushButton;

class ChatNavigation : public QButtonGroup
{
public:
    ChatNavigation(QPushButton *chat, QPushButton *contacts, QPushButton *settings,
                   QPushButton *avatar, QWidget *parent);

private:
    void applyIcons();
    QPushButton *m_chat;
    QPushButton *m_contacts;
    QPushButton *m_settings;
    QPushButton *m_avatar;
};
