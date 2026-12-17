#include "chatscenariofixture.h"
#include "ui/windows/mainwindow.h"
#include "ui/windows/conversationcontroller.h"
#include "ui/chat/textbubble.h"
#include "net/filechannel.h"
#include "services/filetransferservice.h"
#include <QListWidget>
#include <QTextEdit>
#include <algorithm>

class ChatScenarioTest : public ChatScenarioFixture
{
    Q_OBJECT
private slots:
    void initTestCase() { setupScenario(); }
    void cleanupTestCase() { stopHost(); }

    void desktopConversation()
    {
        Peer alice, bob;
        signIn(alice, "desktop01");
        signIn(bob, "desktop02");
        if (QTest::currentTestFailed()) return;
        MainWindow window(alice.info, &alice.client);
        window.show();
        addFriend(alice, bob);
        auto *controller = window.findChild<ConversationController *>();
        auto *input = window.findChild<QTextEdit *>("editInput");
        auto *send = window.findChild<QPushButton *>("btnSend");
        auto *list = window.findChild<QListWidget *>("listChats");
        QVERIFY(controller && input && send && list);
        controller->open(MainWindow::ContactType::Friend, bob.info.uid, bob.info.nickname);
        const QString text = QStringLiteral("中文🙂 Hello");
        input->setPlainText(text);
        QTest::mouseClick(send, Qt::LeftButton);
        QTRY_COMPARE(bob.last(Type::Single_chat)["text"].toString(), text);
        QVERIFY(input->toPlainText().isEmpty());
        const auto id = bob.last(Type::Single_chat)["msg_id"].toInteger();
        QVERIFY(id > 0);
        bob.send(Type::Message_status, Protocol::MessageStatus{id, 3}.toJson());
        QTRY_COMPARE(alice.last(Type::Message_status)["msg_id"].toInteger(), id);
        QCOMPARE(alice.last(Type::Message_status)["state"].toInt(), 3);

        const auto reply = Protocol::SingleChatRequest{alice.info.uid, "reply"}.toJson();
        const auto key = bob.send(Type::Single_chat, reply);
        QTRY_COMPARE(alice.last(Type::Single_chat)["text"].toString(), QString("reply"));
        QTRY_COMPARE(window.findChildren<TextBubble *>().size(), 2);
        const auto saved = alice.last(Type::Single_chat)["msg_id"].toInteger();
        alice.inbox.clear();
        bob.send(Type::Single_chat, reply, key);
        QTRY_COMPARE(alice.last(Type::Single_chat)["msg_id"].toInteger(), saved);
        QCOMPARE(window.findChildren<TextBubble *>().size(), 2);
        QCOMPARE(list->count(), 1);
    }

    void offlineAndGroup()
    {
        Peer a, b, c;
        signIn(a, "groups01");
        signIn(b, "groups02");
        signIn(c, "groups03");
        if (QTest::currentTestFailed()) return;
        addFriend(a, b);
        addFriend(a, c);
        b.client.closeConnection();
        QTRY_VERIFY(!b.client.isEncrypted());
        // 服务端每批发送 32 条，跨过分页边界后仍须有序且唯一。
        for (int i = 0; i < 33; ++i)
            a.send(Type::Single_chat, Protocol::SingleChatRequest{b.info.uid, QString::number(i)}.toJson());
        QTRY_COMPARE(a.last(Type::Single_chat)["text"].toString(), QString("32"));
        QList<QString> texts;
        Peer back;
        connect(&back.client, &ChatClient::messageReceived, &back.client, [&](const Frame &f) {
            if (f.type != Type::Single_chat) return;
            QVERIFY(f.data["offline"].toBool());
            texts.append(f.data["text"].toString());
            const auto id = f.data["msg_id"].toInteger();
            back.send(Type::Message_status, Protocol::MessageStatus{id, 2}.toJson());
        });
        signIn(back, "groups02", false);
        QTRY_COMPARE(texts.size(), 33);
        for (int i = 0; i < 33; ++i)
            QCOMPARE(texts[i], QString::number(i));
        QCOMPARE(back.last(Type::Single_chat)["msg_id"], a.last(Type::Single_chat)["msg_id"]);
        a.send(Type::Group_create, Protocol::GroupCreateRequest{"Test group", "01.png"}.toJson());
        QTRY_VERIFY(!a.last(Type::Group_create_result).isEmpty());
        const auto group = a.last(Type::Group_create_result)["group_id"].toInteger();
        QVERIFY(group > 0);
        for (Peer *peer : {&back, &c}) {
            a.inbox.clear();
            a.send(Type::Group_invite, Protocol::GroupInviteRequest{group, peer->info.uid, "join"}.toJson());
            QTRY_VERIFY(a.last(Type::Group_invite_result)["added"].toBool());
        }
        c.send(Type::Group_chat, Protocol::GroupChatRequest{group, "team"}.toJson());
        for (Peer *peer : {&a, &back, &c}) {
            QTRY_COMPARE(peer->last(Type::Group_chat)["text"].toString(), QString("team"));
            QCOMPARE(peer->last(Type::Group_chat)["from_id"].toInteger(), c.info.uid);
            QCOMPARE(peer->last(Type::Group_chat)["group_id"].toInteger(), group);
        }
    }

    void permissionAndReconnect()
    {
        Peer a, b;
        signIn(a, "recover01");
        signIn(b, "recover02");
        if (QTest::currentTestFailed()) return;
        const auto blocked = a.send(Type::Single_chat,
            Protocol::SingleChatRequest{b.info.uid, "before friendship"}.toJson());
        QTRY_VERIFY(std::any_of(a.inbox.cbegin(), a.inbox.cend(), [&](const Frame &frame) {
            if (frame.type != Type::Operation_result || frame.request_id != blocked)
                return false;
            const auto result = Protocol::OperationResult::fromJson(frame.data);
            return result && !result->ok && !result->message.isEmpty();
        }));
        QVERIFY(b.last(Type::Single_chat).isEmpty());
        addFriend(a, b);
        QSignalSpy lost(&b.client, &ChatClient::connectionLost);
        QSignalSpy restored(&b.client, &ChatClient::sessionRestored);
        b.client.abort();
        QTRY_COMPARE(lost.size(), 1);
        QTRY_COMPARE_WITH_TIMEOUT(restored.size(), 1, 10000);
        QVERIFY(b.client.sessionReady());
        b.send(Type::Single_chat, Protocol::SingleChatRequest{a.info.uid, "back online"}.toJson());
        QTRY_COMPARE(a.last(Type::Single_chat)["text"].toString(), QString("back online"));
    }

    void fileRoundTrip()
    {
        Peer a, b;
        signIn(a, "upload01");
        signIn(b, "upload02");
        if (QTest::currentTestFailed()) return;
        addFriend(a, b);
        FileChannel up(&a.client), down(&b.client);
        FileTransferService upload([&](Type t, const QJsonObject &d) { return up.send(t, d); });
        FileTransferService download([&](Type t, const QJsonObject &d) { return down.send(t, d); });
        connect(&up, &FileChannel::messageReceived, &upload, &FileTransferService::handleMessage);
        connect(&down, &FileChannel::messageReceived, &download, &FileTransferService::handleMessage);
        upload.setPendingBytes([&] { return up.pendingBytes(); });
        connect(&download, &FileTransferService::readPaused, &down, &FileChannel::setReadPaused);
        QSignalSpy uploaded(&upload, &FileTransferService::uploaded);
        QSignalSpy downloaded(&download, &FileTransferService::fileReady);
        QByteArray bytes(1024 * 1024 + 17, 'x');
        bytes.replace(400 * 1024 - 2, 4, "ABCD");
        bytes.append("end");
        QFile source(dir.filePath("source.bin"));
        QVERIFY(source.open(QIODevice::WriteOnly));
        QCOMPARE(source.write(bytes), bytes.size());
        source.close();
        upload.uploadFile("F:" + QString::number(b.info.uid), source.fileName(), true);
        QTRY_COMPARE(uploaded.size(), 1);
        const auto id = uploaded.first()[1].toJsonObject()["id"].toString();
        QVERIFY(!id.isEmpty());
        a.send(Type::Single_chat, Protocol::SingleChatRequest{
            b.info.uid, id, 2, "source.bin", bytes.size()}.toJson());
        QTRY_COMPARE(b.last(Type::Single_chat)["text"].toString(), id);
        QFile result(dir.filePath("received.bin"));
        download.downloadFile(id, result.fileName());
        QTRY_COMPARE(downloaded.size(), 1);
        QVERIFY(result.open(QIODevice::ReadOnly));
        QCOMPARE(result.readAll(), bytes);
    }

    void directLatency()
    {
        Peer sender, receiver;
        signIn(sender, "timing01");
        signIn(receiver, "timing02");
        if (QTest::currentTestFailed()) return;
        addFriend(sender, receiver);
        constexpr int warmup = 10, count = 100;
        QList<qint64> samples;
        QElapsedTimer clock;
        QString request;
        auto next = [&] {
            const auto data = Protocol::SingleChatRequest{
                receiver.info.uid, QString::number(samples.size()) + QString(64, 'x')}.toJson();
            clock.start();
            request = sender.send(Type::Single_chat, data);
        };
        QEventLoop loop;
        QTimer::singleShot(20000, &loop, &QEventLoop::quit);
        connect(&receiver.client, &ChatClient::messageReceived, &loop, [&](const Frame &frame) {
            if (frame.type != Type::Single_chat) return;
            const auto elapsed = clock.nsecsElapsed();
            QCOMPARE(frame.request_id, request);
            QCOMPARE(frame.data["text"].toString(), QString::number(samples.size()) + QString(64, 'x'));
            samples.append(elapsed);
            if (samples.size() < count + warmup) next();
            else loop.quit();
        });
        next();
        loop.exec();
        QCOMPARE(samples.size(), count + warmup);
        samples.remove(0, warmup);
        std::sort(samples.begin(), samples.end());
        qInfo() << "direct TLS latency ms, n=100 p50" << samples[49]/1e6
                << "p95" << samples[94]/1e6 << "p99" << samples[98]/1e6;
    }
};

QTEST_MAIN(ChatScenarioTest)
#include "chatscenariotest.moc"
