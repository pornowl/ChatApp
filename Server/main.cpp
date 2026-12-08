#include <QCoreApplication>
#include "chatserver.h"
#include "logger.h"
#include "servermetrics.h"

#ifdef _WIN32
#include <windows.h>
#endif

// Step 0 骨架：QCoreApplication 没有界面，但照样有事件循环（app.exec()）
// —— 事件循环正是 QTcpServer 异步收发的心脏：
//    newConnection / readyRead / disconnected 全靠它驱动。
//
// 下一步你将在这里创建自己的 ChatServer 类并启动监听。
//
// 「后台运行」备忘（与编译无关，是启动方式）：
//   Linux/WSL:  ./MyChatServer &          —— 挂后台，日志打到当前终端
//               nohup ./MyChatServer &    —— 关终端也活着，日志进 nohup.out
//               systemd service           —— 生产环境的正式做法（以后再说）
//   Windows:    开发期就在 Qt Creator 里跑，日志显示在"应用程序输出"面板；
//               真正的"后台"= Windows 服务，是很后面的话题
int main(int argc, char *argv[])
{
#ifdef _WIN32
    // 日志文件和控制台输出都用 UTF-8；不切代码页时中文会被按 GBK 解成乱码
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
#endif

    QCoreApplication app(argc, argv);

    // 数据目录：%APPDATA%\MyChat\ChatServer
    QCoreApplication::setOrganizationName("MyChat");
    QCoreApplication::setApplicationName("ChatServer");

    Logger::init();
    ServerMetrics::instance().start();

    LOG_INFO() << "MyChatServer starting...";

    int ret = 0;
    {
        ChatServer server;
        if (!server.isReady())
        {
            LOG_CRITICAL() << "服务器未就绪，退出";
            ret = 1;
        }
        else
        {
            ret = app.exec();
        }
    }

    ServerMetrics::instance().stop();
    Logger::shutdown();
    return ret;
}
