#ifndef MEMBERPROFILEDIALOG_H
#define MEMBERPROFILEDIALOG_H

#include <QDialog>
#include <QString>
#include "protocol.h"

class BaseProfile;
class QFrame;
class QGraphicsDropShadowEffect;
class QLabel;
class QPushButton;
class WindowTitleBar;

// 群成员资料卡：BaseProfile + 群昵称；群主额外显示移出群聊按钮。
// 以无边框 Popup 形态展示，点击外部关闭。
class MemberProfileDialog : public QDialog
{
    Q_OBJECT

public:
    explicit MemberProfileDialog(const Protocol::GroupMemberInfo &member,
                                 bool canRemove, QWidget *parent = nullptr);

    bool removeRequested() const { return m_removeRequested; }

private:
    void applyTheme();

    QFrame *m_card = nullptr;
    QGraphicsDropShadowEffect *m_shadow = nullptr;
    BaseProfile *m_profile = nullptr;
    QLabel *m_group_nickname = nullptr;
    QPushButton *m_remove = nullptr;
    bool m_removeRequested = false;
};

#endif // MEMBERPROFILEDIALOG_H
