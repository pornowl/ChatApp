#ifndef INVITEFRIENDSDIALOG_H
#define INVITEFRIENDSDIALOG_H

#include "ui/common/appdialog.h"
#include <QList>
#include <QSet>
#include <QString>
#include "protocol.h"

class QLabel;
class QLineEdit;
class QCheckBox;
class QPushButton;
class QScrollArea;
class QEvent;

// 现代风格的邀请好友进群弹窗。
class InviteFriendsDialog : public AppDialog
{
    Q_OBJECT

public:
    explicit InviteFriendsDialog(const QList<Protocol::FriendInfo> &candidates,
                                 const QSet<qint64> &memberIds, QWidget *parent = nullptr);

    QList<qint64> selectedIds() const;

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    struct FriendRow {
        QWidget *row = nullptr;
        QCheckBox *check = nullptr;
        qint64 friendId = 0;
        bool alreadyMember = false;
        QString searchText;
    };

    void applyContentTheme() override;
    void applyFilter(const QString &keyword);
    void updateSelection();

    QLineEdit *m_search = nullptr;
    QScrollArea *m_scroll = nullptr;
    QLabel *m_empty = nullptr;
    QLabel *m_count = nullptr;
    QPushButton *m_invite = nullptr;
    QList<FriendRow> m_rows;
};

#endif // INVITEFRIENDSDIALOG_H
