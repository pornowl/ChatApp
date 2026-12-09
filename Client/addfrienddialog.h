#ifndef ADDFRIENDDIALOG_H
#define ADDFRIENDDIALOG_H

#include <QDialog>
#include "protocol.h"

class ChatClient;
class WindowTitleBar;
class QLabel;
class QLineEdit;
class QPushButton;
class QStackedWidget;
class QWidget;
class QFrame;
class QResizeEvent;

class AddFriendDialog : public QDialog
{
    Q_OBJECT

public:
    explicit AddFriendDialog(ChatClient *client, QWidget *parent = nullptr);

protected:
    void resizeEvent(QResizeEvent *event) override;

private:
    void applyTheme();
    void searchAccount();
    void sendRequest();
    void showFailure(const QString &text);
    void showCandidate(const Protocol::FriendCandidate &candidate);
    void onClientMessage(const Protocol::MessageData &msg);
    void setStatus(const QString &text, bool error = false);

    ChatClient *m_client = nullptr;
    WindowTitleBar *m_title_bar = nullptr;
    QLineEdit *m_search = nullptr;
    QStackedWidget *m_stack = nullptr;
    QWidget *m_fail_page = nullptr;
    QWidget *m_result_page = nullptr;
    QLabel *m_fail_label = nullptr;
    QFrame *m_result_card = nullptr;
    QLabel *m_avatar = nullptr;
    QLabel *m_name = nullptr;
    QLabel *m_account = nullptr;
    QLabel *m_signature = nullptr;
    QLineEdit *m_message = nullptr;
    QPushButton *m_send = nullptr;
    QLabel *m_status = nullptr;

    Protocol::FriendCandidate m_target;
    QString m_search_request_id;
    QString m_request_id;
};

#endif // ADDFRIENDDIALOG_H
