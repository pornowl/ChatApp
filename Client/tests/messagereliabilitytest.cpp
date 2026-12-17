#include "chatscenariofixture.h"
#include "services/messageservice.h"
#include "ui/windows/mainwindow.h"
#include "ui/windows/conversationcontroller.h"
#include "ui/chat/textbubble.h"
#include <QTextEdit>
#include <QSqlQuery>
#include <memory>

using Contact = MessageService::ContactType;
using State = Protocol::MessageState;

namespace {
// 在传输与消息业务的边界丢弃指定帧。数据库、重试定时器和 TLS 连接均使用真实实现。
struct Endpoint : Peer {
    LocalStore store;
    MessageRepository &repo = store.messageRepo;
    std::unique_ptr<MessageService> service;
    std::function<bool(const Frame &)> dropIncoming;
    std::function<bool(const Frame &)> dropOutgoing;
    QList<Frame> attempts;
    int received = 0;
    QStringList errors;

    bool open(qint64 uid, int retryMs = 5000)
    {
        if (!store.open(uid))
            return false;
        service = std::make_unique<MessageService>(uid, store, retryMs);
        auto *s = service.get();
        QObject::connect(&client, &ChatClient::messageReceived, s, [this](const Frame &frame) {
            if (!dropIncoming || !dropIncoming(frame))
                service->handleMessage(frame);
        });
        QObject::connect(&client, &ChatClient::connectionLost, s, &MessageService::pause);
        QObject::connect(&client, &ChatClient::sessionRestored, s, &MessageService::recover);
        QObject::connect(s, &MessageService::sendRequested, s,
                         [this](Type t, const QJsonObject &data, const QString &request) {
            const Frame frame{t, request, data};
            if (t == Type::Single_chat || t == Type::Group_chat)
                attempts.append(frame);
            if (!dropOutgoing || !dropOutgoing(frame))
                send(t, data, request);
        });
        QObject::connect(s, &MessageService::received, s, [this] { ++received; });
        QObject::connect(s, &MessageService::storageError, s, [this](const QString &err) {
            errors.append(err);
        });
        return true;
    }

    int unread(qint64 peer, int type = 0) const
    {
        return repo.unreadCount(type, peer).value_or(-1);
    }

    int state(qint64 id) const
    {
        return repo.storedState(0, id, true).value_or(-99);
    }
};
}

class MessageReliabilityTest : public ChatScenarioFixture
{
    Q_OBJECT

    void prepare(Endpoint &a, Endpoint &b, const QString &prefix, int retryMs = 5000)
    {
        signIn(a, prefix + "01");
        signIn(b, prefix + "02");
        if (QTest::currentTestFailed()) return;
        addFriend(a, b);
        QVERIFY(a.open(a.info.uid, retryMs));
        QVERIFY(b.open(b.info.uid));
    }

    // 每次重新打开只读连接，避免跨越服务端重启持有 SQLite 文件。
    qint64 scalar(const QString &sql, qint64 uid)
    {
        const auto name = QStringLiteral("check-server");
        qint64 value = -1;
        {
            auto db = QSqlDatabase::addDatabase("QSQLITE", name);
            db.setDatabaseName(dir.filePath("chatserver.db"));
            db.setConnectOptions("QSQLITE_OPEN_READONLY");
            if (db.open()) {
                QSqlQuery q(db);
                q.prepare(sql);
                q.addBindValue(uid);
                if (q.exec() && q.next())
                    value = q.value(0).toLongLong();
            }
        }
        QSqlDatabase::removeDatabase(name);
        return value;
    }

    qint64 saved(qint64 uid)
    {
        return scalar("SELECT count(*) FROM messages WHERE from_id=?", uid);
    }

    qint64 receipts(qint64 uid)
    {
        return scalar("SELECT count(*) FROM pending_receipts WHERE sender_id=?", uid);
    }

private slots:
    void initTestCase() { setupScenario(); }
    void cleanupTestCase() { stopHost(); }

    void lostEchoAndEarlyReceipt()
    {
        Endpoint a, b;
        prepare(a, b, "echo", 500);
        if (QTest::currentTestFailed()) return;
        int echoes = 0;
        a.dropIncoming = [&](const Frame &f) { return f.type == Type::Single_chat && ++echoes == 1; };
        QVERIFY(a.service->send(Contact::Friend, b.info.uid, "once", 0));
        QTRY_COMPARE(b.received, 1);
        const auto id = b.last(Type::Single_chat)["msg_id"].toInteger();
        QVERIFY(id > 0);
        QVERIFY(b.service->readConversation(Contact::Friend, a.info.uid));
        QTRY_COMPARE(a.last(Type::Message_status)["state"].toInt(), int(State::Read));
        QTRY_COMPARE(a.state(id), int(State::Read));
        QTRY_COMPARE(receipts(a.info.uid), 0);
        QCOMPARE(a.attempts.size(), 2);
        QVERIFY(!a.attempts.first().request_id.isEmpty());
        QCOMPARE(a.attempts[0].request_id, a.attempts[1].request_id);
        QCOMPARE(saved(a.info.uid), 1);
        QCOMPARE(b.received, 1);
        QCOMPARE(b.unread(a.info.uid), 0);
        QCOMPARE(b.repo.messages(0, a.info.uid).size(), 1);
        QCOMPARE(a.repo.messages(0, b.info.uid).size(), 1);
        QVERIFY(a.errors.isEmpty() && b.errors.isEmpty());
    }

    void retryBudgetAndLateEcho()
    {
        Endpoint a, b;
        prepare(a, b, "budget", 180);
        if (QTest::currentTestFailed()) return;
        a.dropIncoming = [](const Frame &f) { return f.type == Type::Single_chat; };
        QSignalSpy failed(a.service.get(), &MessageService::failed);
        QVERIFY(a.service->send(Contact::Friend, b.info.uid, "late", 0));
        QTRY_COMPARE(failed.size(), 1);
        QCOMPARE(a.attempts.size(), 3);
        const auto rows = a.repo.messages(0, b.info.uid);
        QCOMPARE(rows.size(), 1);
        QCOMPARE(rows.first().state, -1);
        QVERIFY(a.repo.pendingOutgoing().isEmpty());
        QCOMPARE(saved(a.info.uid), 1);
        QCOMPARE(b.received, 1);
        // 超时后真实回显才到达，仍须合并回原消息。
        const auto id = b.last(Type::Single_chat)["msg_id"].toInteger();
        for (const auto &frame : std::as_const(a.inbox))
            if (frame.type == Type::Single_chat)
                a.service->handleMessage(frame);
        QTRY_COMPARE(a.state(id), int(State::Delivered));
        QCOMPARE(a.repo.messages(0, b.info.uid).size(), 1);
        QCOMPARE(b.unread(a.info.uid), 1);
    }

    void crashAfterCommit()
    {
        qint64 sender = 0, recipient = 0, id = 0;
        QString request;
        {
            Endpoint a, b;
            prepare(a, b, "crash");
            if (QTest::currentTestFailed()) return;
            sender = a.info.uid;
            recipient = b.info.uid;
            a.dropIncoming = [](const Frame &f) { return f.type == Type::Single_chat; };
            b.dropOutgoing = [](const Frame &f) { return f.type == Type::Message_status; };
            QVERIFY(a.service->send(Contact::Friend, recipient, "committed", 0));
            QTRY_COMPARE(b.received, 1);
            request = a.attempts.first().request_id;
            id = b.last(Type::Single_chat)["msg_id"].toInteger();
            QCOMPARE(saved(sender), 1);
            QCOMPARE(a.repo.pendingOutgoing().size(), 1);
            // 仅强制结束由本测试启动的隔离子进程。
            host.kill();
            QVERIFY(host.waitForFinished(5000));
            QTRY_VERIFY(!a.client.isEncrypted() && !b.client.isEncrypted());
            QVERIFY(a.service->send(Contact::Friend, recipient, "queued", 0));
            QCOMPARE(a.attempts.size(), 1);
            QCOMPARE(a.repo.pendingOutgoing().size(), 2);
        }
        startHost();
        Endpoint a, b;
        QVERIFY(b.open(recipient));
        signIn(b, "crash02", false);
        QTRY_COMPARE(b.last(Type::Single_chat)["msg_id"].toInteger(), id);
        QCOMPARE(b.received, 0);
        QCOMPARE(b.unread(sender), 1);
        QVERIFY(a.open(sender));
        signIn(a, "crash01", false);
        a.service->recover();
        QCOMPARE(a.attempts.size(), 2);
        QCOMPARE(a.attempts.first().request_id, request);
        QTRY_COMPARE(b.received, 1);
        QTRY_VERIFY(a.repo.pendingOutgoing().isEmpty());
        QTRY_COMPARE(a.state(id), int(State::Delivered));
        QCOMPARE(saved(sender), 2);
        const auto rows = b.repo.messages(0, sender);
        QCOMPARE(rows.size(), 2);
        QCOMPARE(rows.first().server_id, id);
        QCOMPARE(rows.last().body, QString("queued"));
        QCOMPARE(b.unread(sender), 2);
        QCOMPARE(a.repo.messages(0, recipient).size(), 2);
        QVERIFY(a.errors.isEmpty() && b.errors.isEmpty());
    }

    void desktopSendDuringOutage()
    {
        Peer a;
        Endpoint b;
        signIn(a, "desktopdown01");
        signIn(b, "desktopdown02");
        if (QTest::currentTestFailed()) return;
        QVERIFY(b.open(b.info.uid));
        MainWindow window(a.info, &a.client);
        window.show();
        addFriend(a, b);
        auto *controller = window.findChild<ConversationController *>();
        auto *input = window.findChild<QTextEdit *>("editInput");
        auto *button = window.findChild<QPushButton *>("btnSend");
        QVERIFY(controller && input && button);
        controller->open(Contact::Friend, b.info.uid, b.info.nickname);
        QSignalSpy lost(&a.client, &ChatClient::connectionLost);
        QSignalSpy restored(&a.client, &ChatClient::sessionRestored);
        const auto original = port;
        host.kill();
        QVERIFY(host.waitForFinished(5000));
        QTRY_COMPARE(lost.size(), 1);
        QTRY_VERIFY(!b.client.isEncrypted());
        for (int i = 0; i < 3; ++i) {
            input->setPlainText(QString("outage-%1").arg(i));
            QTest::mouseClick(button, Qt::LeftButton);
            QVERIFY(input->toPlainText().isEmpty());
        }
        QCOMPARE(window.findChildren<TextBubble *>().size(), 3);
        QCOMPARE(b.received, 0);
        startHost();
        QCOMPARE(port, original);
        QTRY_COMPARE_WITH_TIMEOUT(restored.size(), 1, 10000);
        QTRY_VERIFY_WITH_TIMEOUT(b.client.sessionReady(), 10000);
        QTRY_COMPARE(b.received, 3);
        QTRY_COMPARE(scalar("SELECT count(*) FROM messages WHERE from_id=? AND delivered=1",
                            a.info.uid), 3);
        QTRY_COMPARE(receipts(a.info.uid), 0);
        QCOMPARE(saved(a.info.uid), 3);
        QCOMPARE(window.findChildren<TextBubble *>().size(), 3);
        const auto rows = b.repo.messages(0, a.info.uid);
        QCOMPARE(rows.size(), 3);
        for (int i = 0; i < 3; ++i)
            QCOMPARE(rows[i].body, QString("outage-%1").arg(i));
    }

    void receiverStorageUnavailable()
    {
        Endpoint a, b;
        prepare(a, b, "nostore");
        if (QTest::currentTestFailed()) return;
        b.store.close();
        QVERIFY(a.service->send(Contact::Friend, b.info.uid, "persist first", 0));
        QTRY_COMPARE(b.errors.size(), 1);
        QCOMPARE(b.received, 0);
        const auto id = b.last(Type::Single_chat)["msg_id"].toInteger();
        QTRY_COMPARE(a.state(id), int(State::Sent));
        QCOMPARE(scalar("SELECT delivered FROM messages WHERE msg_id=?", id), 0);
        QVERIFY(b.store.open(b.info.uid));
        b.client.abort();
        QTRY_COMPARE_WITH_TIMEOUT(b.received, 1, 10000);
        QTRY_COMPARE(a.state(id), int(State::Delivered));
        QCOMPARE(b.repo.messages(0, a.info.uid).size(), 1);
        QCOMPARE(b.unread(a.info.uid), 1);
        QCOMPARE(b.errors.size(), 1);
    }

    void offlineGroupWithAckGap()
    {
        Endpoint owner, initial;
        prepare(owner, initial, "groupgap");
        if (QTest::currentTestFailed()) return;
        const auto uid = initial.info.uid;
        owner.send(Type::Group_create, Protocol::GroupCreateRequest{"Reliability", "01.png"}.toJson());
        QTRY_VERIFY(!owner.last(Type::Group_create_result).isEmpty());
        const auto group = owner.last(Type::Group_create_result)["group_id"].toInteger();
        QVERIFY(group > 0);
        owner.send(Type::Group_invite, Protocol::GroupInviteRequest{group, uid, "join"}.toJson());
        QTRY_VERIFY(owner.last(Type::Group_invite_result)["added"].toBool());
        initial.client.closeConnection();
        QTRY_VERIFY(!initial.client.isEncrypted());
        initial.service.reset();
        initial.store.close();
        for (int i = 0; i < 65; ++i)
            QVERIFY(owner.service->send(Contact::Group, group, QString::number(i), 0));
        QTRY_VERIFY(owner.repo.pendingOutgoing().isEmpty());
        QCOMPARE(scalar("SELECT count(*) FROM group_messages WHERE group_id=?", group), 65);
        qint64 missing = 0, last = 0;
        {
            Endpoint member;
            QVERIFY(member.open(uid));
            // 留下首条未确认消息，让后两页的确认先到达。
            member.dropOutgoing = [&](const Frame &frame) {
                if (frame.type != Type::Message_status || missing != 0) return false;
                missing = frame.data["msg_id"].toInteger();
                return true;
            };
            signIn(member, "groupgap02", false);
            QTRY_COMPARE(member.received, 65);
            QTRY_COMPARE(scalar("SELECT count(*) FROM group_delivery_acks WHERE user_id=?", uid), 64);
            const auto rows = member.repo.messages(1, group);
            QCOMPARE(rows.size(), 65);
            QCOMPARE(missing, rows.first().server_id);
            for (int i = 0; i < rows.size(); ++i)
                QCOMPARE(rows[i].body, QString::number(i));
            last = rows.last().server_id;
            QCOMPARE(member.unread(group, 1), 65);
        }
        Endpoint back;
        QVERIFY(back.open(uid));
        signIn(back, "groupgap02", false);
        QTRY_COMPARE(back.last(Type::Group_chat)["msg_id"].toInteger(), missing);
        QTRY_COMPARE(scalar("SELECT last_msg_id FROM group_members WHERE user_id=?", uid), last);
        QCOMPARE(scalar("SELECT count(*) FROM group_delivery_acks WHERE user_id=?", uid), 0);
        QCOMPARE(back.received, 0);
        QCOMPARE(back.unread(group, 1), 65);
        QVERIFY(back.service->readConversation(Contact::Group, group));
        QCOMPARE(back.unread(group, 1), 0);
        QVERIFY(back.repo.pendingReads().isEmpty());
        QVERIFY(back.errors.isEmpty() && owner.errors.isEmpty());
    }

    void bidirectionalBurst()
    {
        Endpoint a, b;
        prepare(a, b, "burst");
        if (QTest::currentTestFailed()) return;
        constexpr int count = 100;
        for (int i = 0; i < count; ++i) {
            const auto body = QStringLiteral("同时发送🙂%1").arg(i);
            QVERIFY(a.service->send(Contact::Friend, b.info.uid, body, 0));
            QVERIFY(b.service->send(Contact::Friend, a.info.uid, body, 0));
        }
        QTRY_COMPARE_WITH_TIMEOUT(a.received, count, 15000);
        QTRY_COMPARE_WITH_TIMEOUT(b.received, count, 15000);
        for (Endpoint *me : {&a, &b}) {
            const auto other = me == &a ? b.info.uid : a.info.uid;
            QTRY_COMPARE(scalar("SELECT count(*) FROM messages WHERE from_id=? AND delivered=1",
                                me->info.uid), count);
            QTRY_COMPARE(receipts(me->info.uid), 0);
            QCOMPARE(saved(me->info.uid), count);
            QCOMPARE(me->unread(other), count);
            const auto rows = me->repo.messages(0, other, count * 2 + 1);
            QCOMPARE(rows.size(), 2 * count);
            QSet<qint64> ids;
            int outgoing = 0, incoming = 0;
            for (const auto &m : rows) {
                const auto seq = m.is_self ? outgoing++ : incoming++;
                QCOMPARE(m.body, QStringLiteral("同时发送🙂%1").arg(seq));
                QVERIFY(m.server_id > 0);
                ids.insert(m.server_id);
                QCOMPARE(m.state, int(State::Delivered));
            }
            QCOMPARE(ids.size(), 2 * count);
            QVERIFY(me->errors.isEmpty());
        }
    }

    void temporaryDatabaseFailure()
    {
        Endpoint a, b;
        prepare(a, b, "dbfail", 750);
        if (QTest::currentTestFailed()) return;
        // 只在本轮临时库注入单个用户的写入失败，读操作仍可正常进行。
        const auto name = QStringLiteral("inject-failure");
        {
            auto db = QSqlDatabase::addDatabase("QSQLITE", name);
            db.setDatabaseName(dir.filePath("chatserver.db"));
            QVERIFY(db.open());
            QSqlQuery q(db);
            QVERIFY(q.exec(QString("CREATE TRIGGER test_failure BEFORE INSERT ON messages "
                                   "WHEN NEW.from_id=%1 BEGIN SELECT RAISE(FAIL,'test failure'); END")
                               .arg(a.info.uid)));
            QVERIFY(a.service->send(Contact::Friend, b.info.uid, "retry after failure", 0));
            QTRY_VERIFY(a.last(Type::Operation_result)["retryable"].toBool());
            QCOMPARE(saved(a.info.uid), 0);
            QCOMPARE(b.received, 0);
            QCOMPARE(a.repo.pendingOutgoing().size(), 1);
            QVERIFY(q.exec("DROP TRIGGER test_failure"));
        }
        QSqlDatabase::removeDatabase(name);
        QTRY_COMPARE(b.received, 1);
        QTRY_VERIFY(a.repo.pendingOutgoing().isEmpty());
        QCOMPARE(saved(a.info.uid), 1);
        QCOMPARE(a.attempts.size(), 2);
        QCOMPARE(a.attempts.first().request_id, a.attempts.last().request_id);
        QCOMPARE(b.repo.messages(0, a.info.uid).size(), 1);
        // 同一请求标识若改了内容，应拒绝，不能覆盖首次提交的消息。
        a.inbox.clear();
        a.send(Type::Single_chat, Protocol::SingleChatRequest{b.info.uid, "changed"}.toJson(),
               a.attempts.first().request_id);
        QTRY_VERIFY(!a.last(Type::Operation_result).isEmpty());
        const auto response = Protocol::OperationResult::fromJson(a.last(Type::Operation_result));
        QVERIFY(response && !response->ok && !response->retryable);
        QCOMPARE(saved(a.info.uid), 1);
        QCOMPARE(b.received, 1);
        QCOMPARE(b.repo.messages(0, a.info.uid).first().body, QString("retry after failure"));
    }

    void readProgressAfterRestart()
    {
        Endpoint a;
        qint64 recipient = 0;
        {
            Endpoint b;
            prepare(a, b, "reads");
            if (QTest::currentTestFailed()) return;
            recipient = b.info.uid;
            for (int i = 0; i < 35; ++i)
                QVERIFY(a.service->send(Contact::Friend, recipient, QString::number(i), 0));
            QTRY_COMPARE(b.unread(a.info.uid), 35);
            QTRY_COMPARE(a.state(b.last(Type::Single_chat)["msg_id"].toInteger()), int(State::Delivered));
            a.client.closeConnection();
            QTRY_VERIFY(!a.client.isEncrypted());
            b.service->pause();
            QVERIFY(b.service->readConversation(Contact::Friend, a.info.uid));
            QCOMPARE(b.unread(a.info.uid), 0);
            QCOMPARE(b.repo.pendingReads().size(), 35);
        }
        {
            Endpoint b;
            QVERIFY(b.open(recipient));
            signIn(b, "reads02", false);
            QCOMPARE(b.unread(a.info.uid), 0);
            b.dropIncoming = [](const Frame &f) { return f.type == Type::Message_status; };
            b.service->recover();
            QTRY_COMPARE(receipts(a.info.uid), 35);
            QCOMPARE(b.repo.pendingReads().size(), 35);
        }
        Endpoint b;
        QVERIFY(b.open(recipient));
        signIn(b, "reads02", false);
        b.service->recover();
        QTRY_VERIFY(b.repo.pendingReads().isEmpty());
        QCOMPARE(b.unread(a.info.uid), 0);
        a.client.clearSession();
        signIn(a, "reads01", false);
        QTRY_COMPARE(receipts(a.info.uid), 0);
        const auto sent = a.repo.messages(0, recipient);
        QCOMPARE(sent.size(), 35);
        for (const auto &m : sent)
            QCOMPARE(m.state, int(State::Read));
        QVERIFY(a.errors.isEmpty() && b.errors.isEmpty());
    }
};

QTEST_MAIN(MessageReliabilityTest)
#include "messagereliabilitytest.moc"
