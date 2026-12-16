#include <QtTest>
#include "messageservice.h"

using Type = Protocol::MessageType;
using Peer = MessageService::ContactType;

class MessageServiceTest : public QObject
{
    Q_OBJECT
    QTemporaryDir data{"message-test-XXXXXX"};
    LocalStore store;

private slots:
    void initTestCase()
    {
        QVERIFY(data.isValid());
        QVERIFY(qputenv("MYCHAT_DATA_DIR", QDir::current().relativeFilePath(data.path()).toUtf8()));
        QVERIFY(store.open(1));
    }

    void samePeerIdAndServerId()
    {
        MessageService service(1, store, 10);
        QSignalSpy network(&service, &MessageService::sendRequested);
        QSignalSpy failed(&service, &MessageService::failed);
        service.send(Peer::Friend, 2, "private", 0);
        service.send(Peer::Group, 2, "group", 0);
        QCOMPARE(network.size(), 2);
        QCOMPARE(network[0][0].value<Type>(), Type::Single_chat);
        QCOMPARE(network[1][0].value<Type>(), Type::Group_chat);
        Protocol::SingleChatPush single;
        single.from_id = 1;
        single.to_id = 2;
        single.msg_id = 11;
        single.ts = 100;
        single.text = "private";
        single.request_id = network[0][2].toString();
        Protocol::GroupChatPush group;
        group.from_id = 1;
        group.group_id = 2;
        group.msg_id = 11;
        group.ts = 101;
        group.text = "group";
        group.request_id = network[1][2].toString();
        service.handleMessage({Type::Group_chat, {}, group.toJson()});
        service.handleMessage({Type::Single_chat, {}, single.toJson()});
        service.handleMessage({Type::Message_status, {}, Protocol::MessageStatus{11, 3}.toJson()});
        QTest::qWait(70);
        QCOMPARE(network.size(), 2);
        QVERIFY(failed.isEmpty());
        QCOMPARE(store.messages(0, 2).size(), 1);
        QCOMPARE(store.messages(1, 2).size(), 1);
        QCOMPARE(store.messages(0, 2).first().state, 3);
        QCOMPARE(store.messages(1, 2).first().state, 1);
    }

    void incomingDeduplication()
    {
        MessageService service(1, store);
        QSignalSpy incoming(&service, &MessageService::received);
        Protocol::SingleChatPush single;
        single.from_id = 3;
        single.to_id = 1;
        single.msg_id = 12;
        single.text = "hello";
        Protocol::GroupChatPush group;
        group.from_id = 3;
        group.group_id = 3;
        group.msg_id = 12;
        group.text = "group";
        for (int i = 0; i < 2; ++i)
        {
            service.handleMessage({Type::Single_chat, {}, single.toJson()});
            service.handleMessage({Type::Group_chat, {}, group.toJson()});
        }
        QCOMPARE(incoming.size(), 2);
        QCOMPARE(store.messages(0, 3).size(), 1);
        QCOMPARE(store.messages(1, 3).size(), 1);
        QSignalSpy network(&service, &MessageService::sendRequested);
        service.reportState(0, Protocol::MessageState::Read);
        service.reportState(12, Protocol::MessageState::Delivered);
        QCOMPARE(network.size(), 1);
        QCOMPARE(network.first()[0].value<Type>(), Type::Message_status);
    }

    void selfChatStaysLocal()
    {
        MessageService service(1, store);
        QSignalSpy network(&service, &MessageService::sendRequested);
        service.send(Peer::Friend, 1, "self", 0);
        QVERIFY(network.isEmpty());
        const auto rows = store.messages(0, 1);
        QCOMPARE(rows.size(), 2);
        QVERIFY(rows[0].is_self != rows[1].is_self);
    }

    void rejectionAndTimeout()
    {
        MessageService service(1, store, 10);
        QSignalSpy network(&service, &MessageService::sendRequested);
        QSignalSpy failed(&service, &MessageService::failed);
        service.send(Peer::Friend, 4, "rejected", 0);
        service.reject("unrelated", "ignore");
        QVERIFY(failed.isEmpty());
        service.reject(network.first()[2].toString(), "blocked");
        QCOMPARE(failed.size(), 1);
        QCOMPARE(failed.first()[1].toString(), QString("blocked"));
        service.send(Peer::Group, 4, "timeout", 0);
        QVERIFY(failed.wait(1000));
        QCOMPARE(network.size(), 4);
        QCOMPARE(store.messages(0, 4).value(0).state, -1);
        QCOMPARE(store.messages(1, 4).value(0).state, -1);
    }
};

QTEST_GUILESS_MAIN(MessageServiceTest)
#include "messageservicetest.moc"
