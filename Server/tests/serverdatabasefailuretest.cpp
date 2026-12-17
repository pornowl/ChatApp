#include "idempotencyfixture.h"
#include "services/messageservice.h"
#include "repositories/friendrepository.h"
#include "repositories/grouprepository.h"
#include "services/groupservice.h"
#include "services/friendservice.h"

using namespace IdempotencyTest;

class ServerDatabaseFailureTest : public QObject
{
    Q_OBJECT

    static void checkError(const Gateway &gateway, bool retryable)
    {
        QCOMPARE(gateway.replies.size(), 1);
        const auto frame = gateway.replies.first();
        QCOMPARE(frame.type, Type::Operation_result);
        const auto result = Protocol::OperationResult::fromJson(frame.data);
        QVERIFY(result && !result->ok && !result->message.isEmpty());
        QCOMPARE(result->retryable, retryable);
    }

private slots:
    void init()
    {
        auto db = QSqlDatabase::addDatabase("QSQLITE");
        db.setDatabaseName(":memory:");
        QVERIFY(db.open() && ServerDatabase::initializeSchema() && seed());
    }
    void cleanup() { IdempotencyTest::close(); }

    void permissionFailure()
    {
        Gateway gateway;
        MessageService service(gateway);
        const Protocol::SingleChatRequest req{2, "hello", 0};
        QSqlQuery q;
        QVERIFY(q.exec("ALTER TABLE friends RENAME TO unavailable"));
        service.handleSingleChatMsg(&gateway.alice, {Type::Single_chat, "req", req.toJson()});
        checkError(gateway, true);
        QCOMPARE(scalar("SELECT COUNT(*) FROM messages").toInt(), 0);
        gateway.replies.clear();
        QVERIFY(q.exec("ALTER TABLE unavailable RENAME TO friends"));
        QVERIFY(q.exec("DELETE FROM friends"));
        service.handleSingleChatMsg(&gateway.alice, {Type::Single_chat, "req", req.toJson()});
        checkError(gateway, false);
    }

    void writeFailureAndRetry()
    {
        Gateway gateway;
        MessageService service(gateway);
        GroupService groups(gateway);
        QSqlQuery q;
        QVERIFY(q.exec("PRAGMA query_only=ON"));
        const Protocol::SingleChatRequest req{2, "hello", 0};
        const Protocol::GroupChatRequest group{9, "hello", 0};
        service.handleSingleChatMsg(&gateway.alice, {Type::Single_chat, "req", req.toJson()});
        checkError(gateway, true);
        QCOMPARE(gateway.replies.first().request_id, QString("req"));
        gateway.replies.clear();
        groups.handleGroupChatMsg(&gateway.alice, {Type::Group_chat, "group", group.toJson()});
        checkError(gateway, true);
        QCOMPARE(scalar("SELECT COUNT(*) FROM group_messages").toInt(), 0);
        QVERIFY(q.exec("PRAGMA query_only=OFF"));
        gateway.replies.clear();
        service.handleSingleChatMsg(&gateway.alice, {Type::Single_chat, "req", req.toJson()});
        QCOMPARE(gateway.replies.size(), 2);
        QCOMPARE(scalar("SELECT COUNT(*) FROM messages").toInt(), 1);
    }

    void approvalRollbackRestoresPendingLists()
    {
        Gateway gateway;
        GroupService groups(gateway);
        FriendService friends(gateway);
        QVERIFY(FriendRepository::createRequest(3, 2, 1, "hello"));
        QVERIFY(GroupRepository::createRequest(9, 3, "team", 1));
        QSqlQuery q;
        QVERIFY(q.exec("PRAGMA query_only=ON"));
        const Protocol::FriendRequestReply add{3, true};
        friends.handleFriendRequestReplyMsg(&gateway.bob, {Type::Friend_request_reply, "f", add.toJson()});
        QCOMPARE(gateway.replies.size(), 2);
        QCOMPARE(gateway.replies.first().type, Type::Operation_result);
        const auto pending = Protocol::FriendRequestList::fromJson(gateway.replies.last().data);
        QVERIFY(pending && pending->requests.size() == 1);
        gateway.replies.clear();
        const Protocol::GroupRequestReply join{9, 3, true};
        groups.handleGroupRequestReplyMsg(&gateway.alice, {Type::Group_request_reply, "g", join.toJson()});
        QCOMPARE(gateway.replies.size(), 2);
        QCOMPARE(gateway.replies.first().type, Type::Operation_result);
        const auto pendingGroups = Protocol::GroupRequestList::fromJson(gateway.replies.last().data);
        QVERIFY(pendingGroups && pendingGroups->requests.size() == 1);
        QVERIFY(!GroupRepository::isGroupMember(9, 3));
    }

    void missingOfflineTables()
    {
        Gateway gateway;
        MessageService service(gateway);
        GroupService groups(gateway);
        QSqlQuery q;
        QVERIFY(q.exec("ALTER TABLE messages RENAME TO missing"));
        service.deliverOfflineMessages(&gateway.bob, 2);
        checkError(gateway, false);
        gateway.replies.clear();
        QVERIFY(q.exec("ALTER TABLE group_delivery_acks RENAME TO absent"));
        groups.deliverOfflineGroupMessages(&gateway.bob, 2);
        checkError(gateway, false);
    }

    void unavailableLists()
    {
        Gateway gateway;
        GroupService groups(gateway);
        FriendService friends(gateway);
        QSqlQuery q;
        QVERIFY(q.exec("ALTER TABLE group_members RENAME TO unavailable"));
        groups.handleGroupListMsg(&gateway.bob, {});
        checkError(gateway, false);
        gateway.replies.clear();
        const Protocol::GroupChatRequest group{9, "hello", 0};
        groups.handleGroupChatMsg(&gateway.alice, {Type::Group_chat, "group", group.toJson()});
        checkError(gateway, true);
        gateway.replies.clear();
        QVERIFY(q.exec("ALTER TABLE friends RENAME TO absent"));
        friends.handleFriendListMsg(&gateway.bob, {});
        checkError(gateway, false);
    }
};

QTEST_GUILESS_MAIN(ServerDatabaseFailureTest)
#include "serverdatabasefailuretest.moc"
