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

// 群成员资料卡：BaseProfile + 群昵称；群主额外显示“转移群主”和“移出群聊”。
// 以无边框 Popup 形态展示，点击外部关闭。
class MemberProfileDialog : public QDialog
{
    Q_OBJECT

public:
    explicit MemberProfileDialog(const Protocol::GroupMemberInfo &member,
                                 bool canRemove, bool canTransfer,
                                 QWidget *parent = nullptr);

    bool removeRequested() const { return m_removeRequested; }
    bool transferRequested() const { return m_transferRequested; }

private:
    void applyTheme();

    QFrame *m_card = nullptr;
    QGraphicsDropShadowEffect *m_shadow = nullptr;
    BaseProfile *m_profile = nullptr;
    QLabel *m_group_nickname = nullptr;
    QPushButton *m_transfer = nullptr;
    QPushButton *m_remove = nullptr;
    bool m_transferRequested = false;
    bool m_removeRequested = false;
};

#endif // MEMBERPROFILEDIALOG_H
