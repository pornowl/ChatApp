#ifndef FRIENDDETAIL_H
#define FRIENDDETAIL_H

#include <QWidget>
#include <QString>

class QLabel;
class QPushButton;
class EditableRow;
class QScrollArea;
class QWidget;
class BaseProfile;

// 好友详情：资料行 / 备注 / 删除好友
class FriendDetailWidget : public QWidget
{
    Q_OBJECT

public:
    explicit FriendDetailWidget(QWidget *parent = nullptr);

    void setFriend(qint64 uid, const QString &account,
                   const QString &nickname, const QString &avatar);
    void setProfileDetails(const QString &signature, const QString &remark,
                           bool muted, bool blocked);
    QString remark() const;
    bool muted() const;
    bool blocked() const;
    void showStatus(const QString &text, bool error = false);
    void setDeleteEnabled(bool enabled);
    qint64 friendId() const { return m_uid; }

signals:
    void backRequested();
    void deleteRequested(qint64 uid);
    void settingsRequested(qint64 uid, const QString &remark, bool muted, bool blocked);

private:
    void applyTheme();

    qint64 m_uid = 0;
    QString m_nickname;
    QString m_signature_value;
    QString m_remark_value;
    bool m_muted_value = false;
    bool m_blocked_value = false;

    QWidget *m_content = nullptr;
    QWidget *m_profile_row = nullptr;
    QWidget *m_signature_card = nullptr;
    QLabel *m_signature_text = nullptr;
    QWidget *m_remark_card = nullptr;
    QScrollArea *m_scroll = nullptr;
    BaseProfile *m_profile = nullptr;
    EditableRow *m_remark_row = nullptr;
    QLabel *m_status = nullptr;
    QPushButton *m_delete = nullptr;
};

#endif // FRIENDDETAIL_H
