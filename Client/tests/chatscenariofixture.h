#pragma once

#include "ui/windows/loginwindow.h"
#include "ui/common/theme.h"
#include "net/chatclient.h"
#include <QLineEdit>
#include <QPushButton>
#include <QtTest>

using Type = Protocol::MessageType;
using Frame = Protocol::MessageData;

struct Peer {
    SelfInfo info;
    QList<Frame> inbox;
    ChatClient client;

    Peer()
    {
        QObject::connect(&client, &ChatClient::messageReceived, &client,
                         [this](const Frame &f) { inbox.append(f); });
    }

    QJsonObject last(Type type) const
    {
        for (auto it = inbox.crbegin(); it != inbox.crend(); ++it)
            if (it->type == type)
                return it->data;
        return {};
    }

    QString send(Type type, const QJsonObject &data, const QString &id = {})
    {
        return client.sendMessage(type, data, id);
    }
};

class ChatScenarioFixture : public QObject
{
protected:
    QTemporaryDir dir{"scenario-XXXXXX"};
    QProcess host;
    quint16 port = 0;

    void signIn(Peer &peer, const QString &account, bool create = true)
    {
        peer.client.connectToEndpoint("127.0.0.1", port);
        LoginWindow login(&peer.client);
        login.show();
        QTRY_VERIFY(peer.client.isEncrypted());
        auto field = [&](const char *name) { return login.findChild<QLineEdit *>(name); };
        auto click = [&](const char *name) { login.findChild<QPushButton *>(name)->click(); };
        const QString password = "TestOnly-1234";
        if (create) {
            click("registerPushButton");
            field("newAccLineEdit")->setText(account);
            field("newNameLineEdit")->setText(account);
            field("newPasswdLineEdit")->setText(password);
            click("registerNewAccPushButton");
            QTRY_COMPARE(field("accountLineEdit")->text(), account);
        }
        field("accountLineEdit")->setText(account);
        field("passwdLineEdit")->setText(password);
        connect(&login, &LoginWindow::loginSucceeded, &login,
                [&](const SelfInfo &info) { peer.info = info; });
        click("loginPushButton");
        QTRY_VERIFY(!login.isVisible() && peer.client.sessionReady());
        QVERIFY(peer.info.uid > 0);
    }

    void addFriend(Peer &a, Peer &b)
    {
        a.inbox.clear();
        b.inbox.clear();
        a.send(Type::Friend_request, Protocol::FriendRequestMsg{b.info.uid, "Hello"}.toJson());
        QTRY_COMPARE(b.last(Type::Friend_request_push)["from_id"].toInteger(), a.info.uid);
        b.send(Type::Friend_request_reply, Protocol::FriendRequestReply{a.info.uid, true}.toJson());
        QTRY_VERIFY(!a.last(Type::Friend_list).isEmpty() && !b.last(Type::Friend_list).isEmpty());
    }

    void setupScenario()
    {
        QVERIFY(dir.isValid());
        const auto root = QDir(dir.path()).absolutePath();
        const auto certs = root + "/certs";
        auto python = QStandardPaths::findExecutable("python");
        if (python.isEmpty())
            python = QStandardPaths::findExecutable("python3");
        const QString script = QFINDTESTDATA("../../tools/gen_dev_cert.py");
        QCOMPARE(QProcess::execute(python, {script, "--out", certs}), 0);
        QFile marker(root + "/scenario.running");
        QVERIFY(marker.open(QIODevice::WriteOnly));
        marker.close();
        auto env = QProcessEnvironment::systemEnvironment();
        env.insert("MYCHAT_DATA_DIR", root);
        env.remove("MYCHAT_TLS_CERT");
        env.remove("MYCHAT_TLS_KEY");
        host.setProcessEnvironment(env);
        startHost();
        qputenv("MYCHAT_TLS_CA", (certs + "/server.crt").toLocal8Bit());
        qunsetenv("MYCHAT_TLS_INSECURE");
        qputenv("MYCHAT_DATA_DIR", (root + "/client").toLocal8Bit());
        QCoreApplication::setOrganizationName("ChatScenarioTest");
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, root);
        AppTheme::instance().initialize(qApp);
    }

    void startHost()
    {
        host.start(SCENARIO_HOST, QStringList{QString::number(port)});
        QVERIFY(host.waitForStarted());
        QTRY_VERIFY_WITH_TIMEOUT(host.canReadLine(), 10000);
        port = host.readLine().trimmed().toUShort();
        QVERIFY(port > 0);
    }

    void stopHost()
    {
        QFile::remove(dir.filePath("scenario.running"));
        if (host.state() != QProcess::NotRunning)
            QVERIFY(host.waitForFinished(5000));
    }
};
