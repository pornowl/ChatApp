// 独立进程，使用真实服务端实现。只监听本机随机端口。
#include "chatserver.h"
#include <QCoreApplication>
#include <QDir>
#include <QTextStream>
#include <QTimer>

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const QDir data(qEnvironmentVariable("MYCHAT_DATA_DIR"));
    if (!data.exists("scenario.running"))
        return 1;
    ChatServer server(nullptr, 0);
    if (!server.isReady())
        return 2;
    // 重启恢复测试复用首次分配的端口，仍然只接受本机连接。
    if (app.arguments().size() == 2) {
        const auto port = app.arguments().at(1).toUShort();
        if (port && port != server.serverPort()) {
            server.close();
            if (!server.listen(QHostAddress::LocalHost, port))
                return 3;
        }
    }
    QTextStream(stdout) << server.serverPort() << Qt::endl;
    QTimer timer;
    QObject::connect(&timer, &QTimer::timeout, &app, [&] {
        if (!data.exists("scenario.running"))
            app.quit();
    });
    timer.start(250);
    return app.exec();
}
