#include "idempotencyfixture.h"
#include "messagestore.h"
#include "services/messageservice.h"

using namespace IdempotencyTest;
using Status = MessageSaveStatus;

class MessageIdempotencyTest : public QObject
{
    Q_OBJECT
private slots:
    void cleanup()
    {
        IdempotencyTest::close();
    }

    void repeatedWriteAndConflict()
    {
        QTemporaryDir dir{"direct-XXXXXX"};
        QVERIFY(open(dir));
        QVERIFY(seed());
        MessageWrite m{1, 2, "doc", 2, 123, "request", "notes.txt", 12};
        const auto first = MessageStore::saveOnce(m);
        QCOMPARE(first.status, Status::Inserted);
        QVERIFY(first.messageId > 0);
        for (int i = 0; i < 100; ++i)
        {
            ++m.createdAt;
            const auto retry = MessageStore::saveOnce(m);
            QCOMPARE(retry.status, Status::Duplicate);
            QCOMPARE(retry.messageId, first.messageId);
            QCOMPARE(retry.createdAt, 123);
        }
        auto changed = m;
        changed.body = "different";
        QCOMPARE(MessageStore::saveOnce(changed).status, Status::Conflict);
        changed = m;
        changed.targetId = 3;
        QCOMPARE(MessageStore::saveOnce(changed).status, Status::Conflict);
        changed = m;
        changed.kind = 0;
        QCOMPARE(MessageStore::saveOnce(changed).status, Status::Conflict);
        changed = m;
        changed.fileName = "other.txt";
        QCOMPARE(MessageStore::saveOnce(changed).status, Status::Conflict);
        changed = m;
        ++changed.fileSize;
        QCOMPARE(MessageStore::saveOnce(changed).status, Status::Conflict);
        QCOMPARE(scalar("SELECT COUNT(*) FROM messages").toInt(), 1);
        const auto pending = MessageStore::undelivered(2);
        QCOMPARE(pending.size(), 1);
        QCOMPARE(pending.first().file_name, m.fileName);
        QCOMPARE(pending.first().file_size, m.fileSize);
        m.senderId = 3;
        QCOMPARE(MessageStore::saveOnce(m).status, Status::Inserted);
        m.requestId = "another";
        QCOMPARE(MessageStore::saveOnce(m).status, Status::Inserted);
        QCOMPARE(scalar("SELECT COUNT(*) FROM messages").toInt(), 3);
        IdempotencyTest::close();
    }

    void failedCommitDoesNotAcknowledge()
    {
        QTemporaryDir dir{"commit-XXXXXX"};
        QVERIFY(open(dir));
        QVERIFY(seed());
        // 延迟外键约束只在 COMMIT 检查，模拟 INSERT 成功但整笔事务无法提交。
        QVERIFY(QSqlQuery().exec("CREATE TABLE commit_check(uid INTEGER REFERENCES users(user_id) "
                                 "DEFERRABLE INITIALLY DEFERRED)"));
        QVERIFY(QSqlQuery().exec("CREATE TRIGGER reject_commit AFTER INSERT ON messages "
                                 "BEGIN INSERT INTO commit_check VALUES(999); END"));

        Gateway gateway;
        MessageService service(gateway);
        const Protocol::SingleChatRequest req{2, "hello", 0};
        const Protocol::MessageData message{Type::Single_chat, "commit", req.toJson()};
        service.handleSingleChatMsg(&gateway.alice, message);
        QVERIFY(gateway.replies.isEmpty());
        QCOMPARE(scalar("SELECT COUNT(*) FROM messages").toInt(), 0);
        QVERIFY(QSqlQuery().exec("DROP TRIGGER reject_commit"));
        service.handleSingleChatMsg(&gateway.alice, message);
        QCOMPARE(gateway.replies.size(), 2);
        QCOMPARE(scalar("SELECT COUNT(*) FROM messages").toInt(), 1);
        IdempotencyTest::close();
    }

    void restartAndReplay()
    {
        QTemporaryDir dir{"direct-XXXXXX"};
        QVERIFY(open(dir));
        QVERIFY(seed());
        Protocol::SingleChatRequest req{2, "hello", 0};
        QJsonObject original;
        {
            Gateway gateway;
            MessageService service(gateway);
            service.handleSingleChatMsg(&gateway.alice, {Type::Single_chat, "one", req.toJson()});
            QCOMPARE(gateway.replies.size(), 2);
            original = gateway.replies.last().data;
            const auto push = Protocol::SingleChatPush::fromJson(original);
            QVERIFY(push && push->msg_id > 0 && push->ts > 0);
        }
        IdempotencyTest::close();
        QVERIFY(open(dir));
        Gateway gateway;
        MessageService service(gateway);
        service.handleSingleChatMsg(&gateway.alice, {Type::Single_chat, "one", req.toJson()});
        QCOMPARE(gateway.replies.size(), 2);
        QCOMPARE(gateway.replies.last().data, original);
        QCOMPARE(gateway.replies.last().request_id, QString("one"));
        req.text = "changed";
        for (const QString &id : {QStringLiteral("one"), QString()})
        {
            gateway.replies.clear();
            service.handleSingleChatMsg(&gateway.alice, {Type::Single_chat, id, req.toJson()});
            QCOMPARE(gateway.replies.size(), 1);
            QCOMPARE(gateway.recipients.last(), &gateway.alice);
            QCOMPARE(gateway.replies.first().type, Type::Operation_result);
            const auto error = Protocol::OperationResult::fromJson(gateway.replies.first().data);
            QVERIFY(error && !error->ok);
        }
        QCOMPARE(scalar("SELECT COUNT(*) FROM messages").toInt(), 1);
        IdempotencyTest::close();
    }

    void migrateBothTables()
    {
        QTemporaryDir dir{"legacy-XXXXXX"};
        QVERIFY(dir.isValid());
        {
            auto db = QSqlDatabase::addDatabase("QSQLITE");
            db.setDatabaseName(QDir::current().relativeFilePath(dir.filePath("test.db")));
            QVERIFY(db.open());
            QSqlQuery q;
            QVERIFY(q.exec("CREATE TABLE messages(msg_id INTEGER PRIMARY KEY,from_id INTEGER,to_id INTEGER,"
                           "body TEXT,kind INTEGER,created_at INTEGER,delivered INTEGER,read INTEGER)"));
            QVERIFY(q.exec("CREATE TABLE group_messages(msg_id INTEGER PRIMARY KEY,group_id INTEGER,"
                           "from_id INTEGER,body TEXT,kind INTEGER,created_at INTEGER)"));
            QVERIFY(q.exec("INSERT INTO messages VALUES (41,1,2,'a',0,11,1,1),(42,1,2,'b',0,12,0,0)"));
            QVERIFY(q.exec("INSERT INTO group_messages VALUES (43,9,1,'c',0,13),(44,9,1,'d',0,14)"));
        }
        IdempotencyTest::close();
        QVERIFY(open(dir));
        QVERIFY(ServerDatabase::initializeSchema());
        QCOMPARE(scalar("SELECT COUNT(*) FROM messages WHERE request_id IS NULL").toInt(), 2);
        QCOMPARE(scalar("SELECT COUNT(*) FROM group_messages WHERE request_id IS NULL").toInt(), 2);
        QCOMPARE(scalar("SELECT body FROM messages WHERE msg_id=41 AND read=1").toString(), QString("a"));
        QCOMPARE(scalar("SELECT body FROM group_messages WHERE msg_id=44").toString(), QString("d"));
        const MessageWrite m{1, 2, "new", 0, 123, "new-id", {}};
        QCOMPARE(MessageStore::saveOnce(m).status, Status::Inserted);
        QCOMPARE(MessageStore::saveOnce(m).status, Status::Duplicate);
        IdempotencyTest::close();
    }
};

QTEST_GUILESS_MAIN(MessageIdempotencyTest)
#include "messageidempotencytest.moc"
