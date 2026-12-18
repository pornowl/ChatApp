#ifndef ADDFRIENDDIALOG_H
#define ADDFRIENDDIALOG_H

#include "ui/common/appdialog.h"
#include "protocol.h"

class ChatClient;
class QLabel;
class QLineEdit;
class QPushButton;
class QRadioButton;
class QStackedWidget;
class QWidget;
class BaseProfile;

class AddFriendDialog : public AppDialog
{
    Q_OBJECT

public:
    explicit AddFriendDialog(ChatClient *client, QWidget *parent = nullptr);

private:
    void applyContentTheme() override;
    void resetSearch();
    void search();
    void sendRequest();
    void showFailure(const QString &text);
    void showResult(qint64 id, bool joined, bool requested, bool full = false);
    void onClientMessage(const Protocol::MessageData &msg);
    void setStatus(const QString &text, bool error = false);

    ChatClient *m_client = nullptr;
    QRadioButton *m_group = nullptr;
    QLineEdit *m_search = nullptr;
    QStackedWidget *m_stack = nullptr;
    QWidget *m_fail_page = nullptr;
    QWidget *m_result_page = nullptr;
    QLabel *m_fail_label = nullptr;
    BaseProfile *m_profile = nullptr;
    QLineEdit *m_message = nullptr;
    QPushButton *m_send = nullptr;
    QLabel *m_status = nullptr;

    qint64 m_target_id = 0;
    QString m_search_request_id;
    QString m_request_id;
};

#endif // ADDFRIENDDIALOG_H
