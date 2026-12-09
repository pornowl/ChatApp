#ifndef LOGINWINDOW_H
#define LOGINWINDOW_H

#include <QWidget>
#include <QJsonObject>
#include <QString>

#include "protocol.h"
#include "selfinfo.h"
#include "net/chatclient.h"

class QLabel;
class QResizeEvent;
class WindowTitleBar;

namespace Ui {
class LoginWindow;
}

class LoginWindow : public QWidget
{
    Q_OBJECT

public:
    explicit LoginWindow(ChatClient *chat_client, QWidget *parent = nullptr);
    ~LoginWindow();

protected:
    void resizeEvent(QResizeEvent *event) override;

public slots:
    void onMessageReceived(const Protocol::MessageData &msg);  // 处理服务端消息

signals:
    // 登录成功：窗口只负责“报告结果”，主窗口的创建与生命周期交给 main 里的控制器
    void loginSucceeded(const SelfInfo &info);

private slots:
    void on_registerPushButton_clicked();

    void on_returnPushButton_clicked();

    void on_registerNewAccPushButton_clicked();

    void on_loginPushButton_clicked();

private:
    enum class HintKind { Info, Error, Success };

    // 表单行内提示：错误红字、成功绿字，都在字段下面，不弹窗
    void showLoginMessage(const QString &text, bool error);
    void showRegisterMessage(const QString &text, bool error);

    // 注册页账号栏：失焦时查一次账号是否已存在
    void checkAccountAvailability();
    void showAccountMessage(const QString &text, HintKind kind);

private:
    Ui::LoginWindow *ui;
    ChatClient *m_sc;
    WindowTitleBar *m_title_bar = nullptr;

    QLabel *m_login_message = nullptr;
    QLabel *m_register_message = nullptr;
    QLabel *m_account_message = nullptr;

    QString m_last_checked_account;   // 已经查过的账号，避免每次失焦都发请求
    bool    m_account_exists = false; // 最近一次查重结果
};

#endif // LOGINWINDOW_H
