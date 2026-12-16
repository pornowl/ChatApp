#include <QApplication>
#include <QCoreApplication>
#include <QGuiApplication>
#include <QIcon>

#include "ui/windows/loginwindow.h"
#include "ui/windows/mainwindow.h"
#include "net/chatclient.h"
#include "store/localstore.h"
#include "ui/common/theme.h"

int main(int argc, char *argv[])
{
    QGuiApplication::setHighDpiScaleFactorRoundingPolicy(
        Qt::HighDpiScaleFactorRoundingPolicy::PassThrough);

    // 不要让一个需要原生窗口的子控件把同级的其它控件也强制成原生窗口。
    // 否则主窗口内部会出现覆盖整个客户区的原生子窗口，鼠标命中测试会落到
    // 子窗口上，主窗口的 WM_NCHITTEST 边缘缩放就收不到消息了。
    QCoreApplication::setAttribute(Qt::AA_DontCreateNativeWidgetSiblings);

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
