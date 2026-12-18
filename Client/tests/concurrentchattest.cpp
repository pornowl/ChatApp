#include "chatscenariofixture.h"
#include <QSqlQuery>
#include <algorithm>
#include <array>

// 仅使用专用临时库和本机 TLS 服务。建连、注册与好友关系建立不计入计时。
class ConcurrentChatTest : public ChatScenarioFixture
{
    Q_OBJECT
    static constexpr int clients = 12;
    std::array<Peer, clients> peers;
    QSqlDatabase db;
    qint64 group = 0;

    qint64 scalar(const QString &sql)
    {
        QSqlQuery q(db);
        return q.exec(sql) && q.next() ? q.value(0).toLongLong() : -1;
    }

    void burst(bool isGroup, int rounds)
    {
        const auto type = isGroup ? Type::Group_chat : Type::Single_chat;
        const int requests = clients * rounds;
        const int frames = requests * (isGroup ? clients : 2);
        QElapsedTimer clock;
        QList<qint64> delays;
        QHash<QString, qint64> start, serverIds;
        std::array<QSet<qint64>, clients> deliveries;
        int sequence[clients][clients] = {};
        QHash<qint64, int> index;
        QString failure;
        QEventLoop loop;
        QTimer::singleShot(30000, &loop, &QEventLoop::quit);
        for (int i = 0; i < clients; ++i) {
            auto &p = peers[i];
            p.inbox.clear();
            index.insert(p.info.uid, i);
            connect(&p.client, &ChatClient::messageReceived, &loop, [&, i](const Frame &frame) {
                if (frame.type != type || !failure.isEmpty()) return;
                const auto now = clock.nsecsElapsed();
                const auto &data = frame.data;
                const auto id = data[Field::MSG_ID].toInteger();
                const auto sender = index.value(data[Field::FROM_ID].toInteger(), -1);
                const auto body = data[Field::TEXT].toString();
                const auto key = data[Field::REQUEST_ID].toString();
                const auto recipient = (sender + 1) % clients;
                if (sender < 0 || id <= 0 || !start.contains(key) || deliveries[i].contains(id)
                    || serverIds.value(key, id) != id)
                    failure = "unexpected request or duplicate message";
                else if ((isGroup && data[Field::GROUP_ID].toInteger() != group)
                         || (!isGroup && ((i != sender && i != recipient)
                             || data[Field::TO_ID].toInteger() != peers[recipient].info.uid)))
                    failure = "wrong recipient";
                else if (body != QString("peer-%1-%2").arg(sender).arg(sequence[i][sender]++))
                    failure = "body or sender order mismatch";
                if (!failure.isEmpty()) {
                    loop.quit();
                    return;
                }
                deliveries[i].insert(id);
                serverIds.insert(key, id);
                if (i != sender)
                    delays.append(now - start.value(key));
                if (isGroup || i != sender)
                    peers[i].send(Type::Message_status, Protocol::MessageStatus{
                        id, int(Protocol::MessageState::Delivered), isGroup ? group : 0}.toJson());
                if (delays.size() + serverIds.size() == frames) {
                    int actual = 0;
                    for (const auto &seen : deliveries) actual += seen.size();
                    if (actual == frames) loop.quit();
                }
            });
        }
        clock.start();
        for (int seq = 0; seq < rounds; ++seq) {
            for (int i = 0; i < clients; ++i) {
                const auto body = QString("peer-%1-%2").arg(i).arg(seq);
                const auto data = isGroup ? Protocol::GroupChatRequest{group, body}.toJson()
                    : Protocol::SingleChatRequest{peers[(i + 1) % clients].info.uid, body}.toJson();
                const auto key = QUuid::createUuid().toString(QUuid::WithoutBraces);
                start.insert(key, clock.nsecsElapsed());
                QCOMPARE(peers[i].send(type, data, key), key);
            }
        }
        loop.exec();
        const auto elapsed = clock.nsecsElapsed();
        QVERIFY2(failure.isEmpty(), qPrintable(failure));
        QCOMPARE(serverIds.size(), requests);
        QCOMPARE(delays.size(), frames - requests);
        for (int i = 0; i < clients; ++i) {
            QCOMPARE(deliveries[i].size(), frames / clients);
            QVERIFY(peers[i].client.sessionReady());
        }
        if (isGroup) {
            QCOMPARE(scalar("SELECT count(*) FROM group_messages"), requests);
            QTRY_COMPARE_WITH_TIMEOUT(scalar("SELECT count(*) FROM group_members WHERE last_msg_id="
                                            "(SELECT max(msg_id) FROM group_messages)"), clients, 20000);
        } else {
            QCOMPARE(scalar("SELECT count(*) FROM messages"), requests);
            QTRY_COMPARE_WITH_TIMEOUT(scalar("SELECT count(*) FROM messages WHERE delivered=1"), requests, 20000);
        }
        std::sort(delays.begin(), delays.end());
        auto ms = [&](int percent) { return delays[(delays.size()*percent+99)/100-1] / 1e6; };
        qInfo() << (isGroup ? "group" : "direct") << "requests" << requests << "remote" << delays.size()
                << "elapsed_ms" << elapsed/1e6 << "requests/s" << requests*1e9/elapsed
                << "p50_ms" << ms(50) << "p95_ms" << ms(95) << "p99_ms" << ms(99);
    }

private slots:
    void initTestCase()
    {
        setupScenario();
        if (QTest::currentTestFailed()) return;
        db = QSqlDatabase::addDatabase("QSQLITE", "bench");
        db.setDatabaseName(dir.filePath("chatserver.db"));
        db.setConnectOptions("QSQLITE_OPEN_READONLY");
        QVERIFY(db.open());
        for (int i = 0; i < clients; ++i) {
            signIn(peers[i], QString("load%1").arg(i + 100));
            if (QTest::currentTestFailed()) return;
        }
        for (int i = 0; i < clients; ++i) {
            addFriend(peers[i], peers[(i + 1) % clients]);
            if (QTest::currentTestFailed()) return;
        }
    }

    void direct() { burst(false, 50); }

    void groupFanout()
    {
        auto &owner = peers.front();
        for (int i = 2; i < clients - 1; ++i) {
            addFriend(owner, peers[i]);
            if (QTest::currentTestFailed()) return;
        }
        owner.send(Type::Group_create, Protocol::GroupCreateRequest{"Bench", "01.png"}.toJson());
        QTRY_VERIFY(!owner.last(Type::Group_create_result).isEmpty());
        group = owner.last(Type::Group_create_result)[Field::GROUP_ID].toInteger();
        QVERIFY(group > 0);
        for (int i = 1; i < clients; ++i) {
            owner.inbox.clear();
            owner.send(Type::Group_invite, Protocol::GroupInviteRequest{group, peers[i].info.uid, "join"}.toJson());
            QTRY_VERIFY(owner.last(Type::Group_invite_result)["added"].toBool());
        }
        QCOMPARE(scalar("SELECT count(*) FROM group_members"), clients);
        burst(true, 20);
    }

    void cleanupTestCase()
    {
        for (auto &peer : peers) peer.client.closeConnection();
        db.close();
        db = {};
        QSqlDatabase::removeDatabase("bench");
        stopHost();
    }
};

QTEST_MAIN(ConcurrentChatTest)
#include "concurrentchattest.moc"
