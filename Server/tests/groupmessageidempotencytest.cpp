#include "idempotencyfixture.h"
#include "repositories/groupmessagerepository.h"
#include "messagestore.h"
#include "services/groupservice.h"

using namespace IdempotencyTest;
using Status = MessageSaveStatus;

class GroupMessageIdempotencyTest : public QObject
{
    Q_OBJECT
private slots:
    void cleanup()
    {
        IdempotencyTest::close();
    }

    void duplicateDoesNotMoveCursor()
    {
        QTemporaryDir dir{"group-XXXXXX"};
        QVERIFY(open(dir));
        QVERIFY(seed());
        MessageWrite m{1, 9, "hello", 0, 100, "same-key", {}};
        const auto first = GroupMessageRepository::saveOnce(m, {1});
        QCOMPARE(first.status, Status::Inserted);
        QVERIFY(first.messageId > 0);
        m.createdAt = 200;
        const auto second = GroupMessageRepository::saveOnce(m, {1, 2});
        QCOMPARE(second.status, Status::Duplicate);
        QCOMPARE(second.messageId, first.messageId);
        QCOMPARE(second.createdAt, 100);
        const auto cursors = GroupMessageRepository::cursors(2);
        QCOMPARE(cursors.size(), 1);
        QCOMPARE(cursors.first().last_msg_id, 0);
        m.targetId = 10;
        QCOMPARE(GroupMessageRepository::saveOnce(m, {1}).status, Status::Conflict);
        m.targetId = 2;
        QCOMPARE(MessageStore::saveOnce(m).status, Status::Inserted);
        QCOMPARE(scalar("SELECT COUNT(*) FROM group_messages").toInt(), 1);
        IdempotencyTest::close();
    }

    void rollbackDoesNotConsumeKey()
    {
        QTemporaryDir dir{"group-XXXXXX"};
        QVERIFY(open(dir));
        QVERIFY(seed());
        const MessageWrite m{1, 9, "hello", 0, 100, "retry", {}};
        QVERIFY(QSqlQuery().exec("CREATE TRIGGER reject_cursor BEFORE UPDATE ON group_members "
                                 "BEGIN SELECT RAISE(ABORT,'cursor failure'); END"));
        QCOMPARE(GroupMessageRepository::saveOnce(m, {1}).status, Status::Failed);
        QCOMPARE(scalar("SELECT COUNT(*) FROM group_messages").toInt(), 0);
        QVERIFY(QSqlQuery().exec("DROP TRIGGER reject_cursor"));
        QCOMPARE(GroupMessageRepository::saveOnce(m, {1}).status, Status::Inserted);
        IdempotencyTest::close();
    }

    void restartAndReplay()
    {
        QTemporaryDir dir{"group-XXXXXX"};
        QVERIFY(open(dir));
        QVERIFY(seed());
        Protocol::GroupChatRequest req{9, "photo", 2, "photo.png", 123};
        QJsonObject original;
        {
            Gateway gateway;
            GroupService service(gateway);
            service.handleGroupChatMsg(&gateway.alice, {Type::Group_chat, "one", req.toJson()});
            QCOMPARE(gateway.replies.size(), 2);
            original = gateway.replies.first().data;
            const auto push = Protocol::GroupChatPush::fromJson(original);
            QVERIFY(push && push->msg_id > 0 && push->ts > 0);
        }
        IdempotencyTest::close();
        QVERIFY(open(dir));
        Gateway gateway;
        GroupService service(gateway);
        service.handleGroupChatMsg(&gateway.alice, {Type::Group_chat, "one", req.toJson()});
        QCOMPARE(gateway.replies.size(), 2);
        QCOMPARE(gateway.replies.first().data, original);
        QVERIFY(gateway.recipients.contains(&gateway.alice));
        QVERIFY(gateway.recipients.contains(&gateway.bob));
        const auto offline = GroupMessageRepository::after(9, 0);
        QCOMPARE(offline.size(), 1);
        QCOMPARE(offline.first().file_name, req.file_name);
        QCOMPARE(offline.first().file_size, req.file_size);
        req.file_name = "different.png";
        service.handleGroupChatMsg(&gateway.alice, {Type::Group_chat, "one", req.toJson()});
        QCOMPARE(gateway.replies.size(), 3);
        QCOMPARE(gateway.recipients.last(), &gateway.alice);
        QCOMPARE(gateway.replies.last().type, Type::Operation_result);
        QCOMPARE(gateway.replies.last().request_id, QString("one"));
        QCOMPARE(scalar("SELECT COUNT(*) FROM group_messages").toInt(), 1);
        IdempotencyTest::close();
    }
};

QTEST_GUILESS_MAIN(GroupMessageIdempotencyTest)
#include "groupmessageidempotencytest.moc"
