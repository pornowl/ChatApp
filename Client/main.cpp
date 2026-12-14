#include <QApplication>
#include <QGuiApplication>
#include <QIcon>

#include "loginwindow.h"
#include "mainwindow.h"
#include "net/chatclient.h"
#include "store/localstore.h"
#include "theme.h"

int main(int argc, char *argv[])
{
    QGuiApplication::setHighDpiScaleFactorRoundingPolicy(
        Qt::HighDpiScaleFactorRoundingPolicy::PassThrough);

    QApplication app(argc, argv);

    // 数据目录：%APPDATA%\MyChat\ChatClient（装到 Program Files 里也能写本地消息库）
    QApplication::setOrganizationName("MyChat");
    QApplication::setApplicationName("ChatClient");

    // 数据目录下固定创建一个 Download 文件夹，文件消息统一下载到这里。
    LocalStore::downloadDirectory();

    AppTheme::instance().initialize(&app);
    app.setWindowIcon(QIcon(QStringLiteral(":/icon/chat_app.ico")));

    // ChatClient 归 app 所有：登录窗口/主窗口被销毁时，TCP 连接依然存活
    ChatClient *chat_client = new ChatClient(&app);

    // 登录窗口改成堆分配 + WA_DeleteOnClose：登录成功后 close() 会走 deleteLater，
    // 对象连同它和 ChatClient 之间的信号连接一起被清理，不会留下“僵尸接收者”
    auto *login_window = new LoginWindow(chat_client);
    login_window->setAttribute(Qt::WA_DeleteOnClose);

    // 主窗口由谁创建由 main 决定；LoginWindow 只负责发出“登录成功”这个事实
    QObject::connect(login_window, &LoginWindow::loginSucceeded, &app,
                     [chat_client](const SelfInfo &info)
    {
        auto *main_window = new MainWindow(info, chat_client);
        main_window->setAttribute(Qt::WA_DeleteOnClose);
        main_window->show();
    });

    login_window->show();

    return app.exec(); // 进入事件循环，开始分发鼠标/键盘/网络/定时器事件
}
