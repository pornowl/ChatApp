#include "idempotencyfixture.h"
#include "messagestore.h"
#include "repositories/groupmessagerepository.h"
#include "services/groupservice.h"
#include "services/messageservice.h"

using namespace IdempotencyTest;
using Status = Protocol::MessageStatus;
namespace Groups = GroupMessageRepository;

class ServerDeliveryTest : public QObject
{
    Q_OBJECT

    static Protocol::MessageData ack(qint64 id, int state, qint64 group = 0, bool confirm = false)
    {
        return {Type::Message_status, {}, Status{id, state, group, confirm}.toJson()};
    }

private slots:
    void init()
    {
        auto db = QSqlDatabase::addDatabase("QSQLITE");
        db.setDatabaseName(":memory:");
        QVERIFY(db.open());
        QVERIFY(ServerDatabase::initializeSchema());
        QVERIFY(seed());
    }

    void cleanup()
    {
        IdempotencyTest::close();
    }

    void privateReplayAndReceiptSync()
    {
        Gateway gateway;
        MessageService service(gateway);
        Protocol::SingleChatRequest req{2, "hello", 0};
        service.handleSingleChatMsg(&gateway.alice, {Type::Single_chat, "req", req.toJson()});
        QCOMPARE(gateway.replies.size(), 2);
        const auto rows = MessageStore::undelivered(2);
        QCOMPARE(rows.size(), 1);
        const auto id = rows.first().msg_id;
        service.handleMessageStatusMsg(&gateway.alice, ack(id, 3));
        QCOMPARE(MessageStore::undelivered(2).size(), 1);
        gateway.replies.clear();
        service.deliverOfflineMessages(&gateway.bob, 2);
        service.deliverOfflineMessages(&gateway.bob, 2);
        QCOMPARE(gateway.replies.size(), 2);
        QCOMPARE(gateway.replies.first().data, gateway.replies.last().data);
        service.handleMessageStatusMsg(&gateway.bob, ack(id, 2));
        QVERIFY(MessageStore::undelivered(2).isEmpty());
        service.handleMessageStatusMsg(&gateway.bob, ack(id, 3));
        service.handleMessageStatusMsg(&gateway.alice, ack(id, 2, 0, true));
        gateway.replies.clear();
        service.deliverOfflineMessages(&gateway.alice, 1);
        QCOMPARE(gateway.replies.size(), 1);
        const auto status = Status::fromJson(gateway.replies.first().data);
        QVERIFY(status && status->sync && status->state == 3);
        service.handleMessageStatusMsg(&gateway.alice, ack(id, 3, 0, true));
        QVERIFY(MessageStore::receipts(1, 100).isEmpty());
    }

    void groupGapsAndDuplicateAck()
    {
        Gateway gateway;
        GroupService groups(gateway);
        MessageService service(gateway);
        const Protocol::GroupChatRequest req{9, "hello", 0};
        groups.handleGroupChatMsg(&gateway.alice, {Type::Group_chat, "first", req.toJson()});
        QCOMPARE(gateway.replies.size(), 2);
        const auto first = Protocol::GroupChatPush::fromJson(gateway.replies.first().data);
        QVERIFY(first && first->ack_required);
        QCOMPARE(Groups::cursors(2).first().last_msg_id, 0);
        const auto other = Groups::saveOnce({1, 10, "gap", 0, 2, "gap", {}});
        const auto last = Groups::saveOnce({1, 9, "last", 0, 3, "last", {}});
        QVERIFY(first->msg_id < other.messageId && other.messageId < last.messageId);
        QVERIFY(!Groups::acknowledge(9, 2, other.messageId));
        QVERIFY(!Groups::acknowledge(9, 3, last.messageId));
        service.handleMessageStatusMsg(&gateway.bob, ack(last.messageId, 2, 9));
        service.handleMessageStatusMsg(&gateway.bob, ack(last.messageId, 2, 9));
        QCOMPARE(Groups::cursors(2).first().last_msg_id, 0);
        gateway.replies.clear();
        groups.deliverOfflineGroupMessages(&gateway.bob, 2);
        QCOMPARE(gateway.replies.size(), 1);
        const auto replay = Protocol::GroupChatPush::fromJson(gateway.replies.first().data);
        QVERIFY(replay && replay->msg_id == first->msg_id && replay->ack_required);
        service.handleMessageStatusMsg(&gateway.bob, ack(first->msg_id, 2, 9));
        QCOMPARE(Groups::cursors(2).first().last_msg_id, last.messageId);
        QVERIFY(Groups::pending(2, 10).isEmpty());
        QCOMPARE(scalar("SELECT COUNT(*) FROM group_delivery_acks").toInt(), 0);
        const auto own = Groups::pending(1, 10);
        QCOMPARE(own.size(), 3);
        QCOMPARE(own.first().request_id, QString("first"));
    }

    void restartPreservesGapsAndReceipts()
    {
        IdempotencyTest::close();
        QTemporaryDir dir;
        QVERIFY(IdempotencyTest::open(dir));
        QVERIFY(seed());
        QVERIFY(MessageStore::save(1, 2, "private", 1));
        const auto id = MessageStore::undelivered(2).first().msg_id;
        QVERIFY(MessageStore::acknowledge(2, id, 3));
        const auto first = Groups::saveOnce({1, 9, "first", 0, 1, "a", {}});
        const auto second = Groups::saveOnce({1, 9, "second", 0, 2, "b", {}});
        QVERIFY(Groups::acknowledge(9, 2, second.messageId));
        IdempotencyTest::close();
        QVERIFY(IdempotencyTest::open(dir));
        QVERIFY(MessageStore::undelivered(2).isEmpty());
        int effective = 0;
        QVERIFY(MessageStore::acknowledge(2, id, 2, &effective));
        QCOMPARE(effective, 3);
        const auto statuses = MessageStore::receipts(1, 100);
        QCOMPARE(statuses.size(), 1);
        QCOMPARE(statuses.first().state, 3);
        const auto pending = Groups::pending(2, 32);
        QCOMPARE(pending.size(), 1);
        QCOMPARE(pending.first().msg_id, first.messageId);
        QVERIFY(Groups::acknowledge(9, 2, first.messageId));
        QVERIFY(Groups::pending(2, 32).isEmpty());
        IdempotencyTest::close();
    }

    void skippedAckDoesNotBlockNextPage()
    {
        Gateway gateway;
        MessageService service(gateway);
        for (int i = 1; i <= 35; ++i)
            QVERIFY(MessageStore::save(1, 2, "private", i));
        service.deliverOfflineMessages(&gateway.bob, 2);
        QCOMPARE(gateway.replies.size(), 32);
        const auto tail = Protocol::SingleChatPush::fromJson(gateway.replies.last().data);
        QVERIFY(tail);
        service.handleMessageStatusMsg(&gateway.bob, ack(tail->msg_id, 2));
        QSet<qint64> received;
        for (const auto &frame : gateway.replies)
        {
            if (frame.type == Type::Message_status)
                continue; // 发送方同时收到送达回执
            const auto push = Protocol::SingleChatPush::fromJson(frame.data);
            QVERIFY(push && !received.contains(push->msg_id));
            received.insert(push->msg_id);
        }
        QCOMPARE(received.size(), 35);
        QCOMPARE(MessageStore::undelivered(2).size(), 34);
        gateway.replies.clear();
        service.deliverOfflineMessages(&gateway.bob, 2);
        QCOMPARE(gateway.replies.size(), 32);
    }

    void resumeBatches()
    {
        Gateway gateway;
        GroupService groups(gateway);
        MessageService service(gateway);
        for (int i = 1; i <= 71; ++i)
        {
            QVERIFY(MessageStore::save(1, 2, "private", i));
            QVERIFY(Groups::saveOnce({1, 9, "group", 0, i, QString::number(i), {}}).success());
        }
        service.deliverOfflineMessages(&gateway.bob, 2);
        groups.deliverOfflineGroupMessages(&gateway.bob, 2);
        QVERIFY(gateway.replies.size() < 142);
        int direct = 0, group = 0;
        for (int i = 0; i < gateway.replies.size() && i < 500; ++i)
        {
            const auto msg = gateway.replies[i];
            if (msg.type == Type::Single_chat)
            {
                const auto push = Protocol::SingleChatPush::fromJson(msg.data);
                QVERIFY(push);
                service.handleMessageStatusMsg(&gateway.bob, ack(push->msg_id, 2));
                ++direct;
            }
            else if (msg.type == Type::Group_chat)
            {
                const auto push = Protocol::GroupChatPush::fromJson(msg.data);
                QVERIFY(push);
                service.handleMessageStatusMsg(&gateway.bob, ack(push->msg_id, 2, 9));
                ++group;
            }
        }
        QCOMPARE(direct, 71);
        QCOMPARE(group, 71);
        QVERIFY(MessageStore::undelivered(2).isEmpty());
        QVERIFY(Groups::pending(2, 10).isEmpty());
    }
};

QTEST_GUILESS_MAIN(ServerDeliveryTest)
#include "serverdeliverytest.moc"
