#ifndef FRIENDDETAIL_H
#define FRIENDDETAIL_H

#include <QWidget>
#include <QString>

class QLabel;
class QPushButton;
class QResizeEvent;

// 好友详情页：头像 / 昵称 / 账号 + 底部删除好友
class FriendDetailWidget : public QWidget
{
    Q_OBJECT

public:
    explicit FriendDetailWidget(QWidget *parent = nullptr);

    void setFriend(qint64 uid, const QString &account,
                   const QString &nickname, const QString &avatar);
    void showStatus(const QString &text, bool error = false);
    void setDeleteEnabled(bool enabled);
    qint64 friendId() const { return m_uid; }

signals:
    void backRequested();
    void deleteRequested(qint64 uid);

protected:
    void resizeEvent(QResizeEvent *event) override;

private:
    qint64 m_uid = 0;
    QString m_nickname;
    QLabel *m_avatar = nullptr;
    QLabel *m_name = nullptr;
    QLabel *m_account = nullptr;
    QLabel *m_status = nullptr;
    QPushButton *m_delete = nullptr;
    int m_status_token = 0;
};

#endif // FRIENDDETAIL_H
