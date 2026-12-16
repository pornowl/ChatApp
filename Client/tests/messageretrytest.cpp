#include <QtTest>
#include "messageretrymanager.h"

class MessageRetryTest : public QObject
{
    Q_OBJECT

private slots:
    void retriesPreservePayload()
    {
        MessageRetryManager manager(nullptr, 10);
        QSignalSpy sent(&manager, &MessageRetryManager::sendRequested);
        QSignalSpy failed(&manager, &MessageRetryManager::sendFailed);
        const QJsonObject data{{"text", "hello"}};
        manager.send(Protocol::MessageType::Group_chat, data, "a");
        QCOMPARE(sent.size(), 1);
        QVERIFY(failed.wait(1000));
        QCOMPARE(failed.first().first().toString(), QString("a"));
        QTest::qWait(50);
        QCOMPARE(failed.size(), 1);
        QCOMPARE(sent.size(), 3);
        for (const auto &args : sent)
        {
            QCOMPARE(args[0].value<Protocol::MessageType>(), Protocol::MessageType::Group_chat);
            QCOMPARE(args[1].toJsonObject(), data);
            QCOMPARE(args[2].toString(), QString("a"));
        }
    }

    void finishStopsOnlyMatchingRequest()
    {
        MessageRetryManager manager(nullptr, 10);
        QSignalSpy sent(&manager, &MessageRetryManager::sendRequested);
        QSignalSpy failed(&manager, &MessageRetryManager::sendFailed);
        manager.send(Protocol::MessageType::Single_chat, {}, "a");
        manager.send(Protocol::MessageType::Group_chat, {}, "b");
        manager.finish("a");
        QVERIFY(failed.wait(1000));
        QCOMPARE(failed.first().first().toString(), QString("b"));
        QCOMPARE(sent.size(), 4);
        QCOMPARE(sent[2].last().toString(), QString("b"));
        QCOMPARE(sent[3].last().toString(), QString("b"));
    }

    void ignoresEmptyAndDuplicateIds()
    {
        MessageRetryManager manager;
        QSignalSpy sent(&manager, &MessageRetryManager::sendRequested);
        manager.send(Protocol::MessageType::Single_chat, {}, {});
        manager.send(Protocol::MessageType::Single_chat, {}, "a");
        manager.send(Protocol::MessageType::Single_chat, {}, "a");
        QCOMPARE(sent.size(), 1);
        QCOMPARE(sent.first().last().toString(), QString("a"));
    }
};

QTEST_GUILESS_MAIN(MessageRetryTest)
#include "messageretrytest.moc"
