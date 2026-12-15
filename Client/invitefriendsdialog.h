#ifndef INVITEFRIENDSDIALOG_H
#define INVITEFRIENDSDIALOG_H

#include <QDialog>
#include <QList>
#include <QSet>
#include <QString>
#include "protocol.h"

class QLabel;
class QLineEdit;
class QCheckBox;
class QPushButton;
class QScrollArea;
class QResizeEvent;
class QFrame;
class QGraphicsDropShadowEffect;
class QEvent;
class WindowTitleBar;

// 现代风格的邀请好友进群弹窗。
class InviteFriendsDialog : public QDialog
{
    Q_OBJECT

public:
    explicit InviteFriendsDialog(const QList<Protocol::FriendInfo> &candidates,
                                 const QSet<qint64> &memberIds, QWidget *parent = nullptr);

    QList<qint64> selectedIds() const;

protected:
    void resizeEvent(QResizeEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    struct FriendRow {
        QWidget *row = nullptr;
        QCheckBox *check = nullptr;
        qint64 friendId = 0;
        bool alreadyMember = false;
        QString searchText;
    };

    void applyTheme();
    void applyFilter(const QString &keyword);
    void updateSelection();

    WindowTitleBar *m_title_bar = nullptr;
    QFrame *m_card = nullptr;
    QGraphicsDropShadowEffect *m_shadow = nullptr;
    QLineEdit *m_search = nullptr;
    QScrollArea *m_scroll = nullptr;
    QLabel *m_empty = nullptr;
    QLabel *m_count = nullptr;
    QPushButton *m_invite = nullptr;
    QPushButton *m_cancel = nullptr;
    QList<FriendRow> m_rows;
};

#endif // INVITEFRIENDSDIALOG_H
