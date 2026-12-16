#include <QtTest>
#include <QSqlQuery>
#include "localstore.h"

class LocalStoreTest : public QObject
{
    Q_OBJECT
    QTemporaryDir data{"local-store-XXXXXX"};

private slots:
    void initTestCase()
    {
        QVERIFY(data.isValid());
        QVERIFY(qputenv("MYCHAT_DATA_DIR", QDir::current().relativeFilePath(data.path()).toUtf8()));
    }

    void accountIsolationAndReopen()
    {
        const auto initial = QSqlDatabase::connectionNames().size();
        LocalStore store;
        auto &messages = store.messageRepo;
        QVERIFY(!messages.saveMessage(0, 5, false, "closed", 1));
        QVERIFY(store.open(1));
        QVERIFY(store.saveMessage(0, 5, false, "first", 1, 10));
        QVERIFY(store.open(2));
        QVERIFY(messages.messages(0, 5).isEmpty());
        QVERIFY(messages.saveMessage(0, 5, false, "second", 2, 10));
        LocalStore other;
        QVERIFY(other.open(1));
        QCOMPARE(other.messages(0, 5).value(0).body, QString("first"));
        QCOMPARE(store.messages(0, 5).value(0).body, QString("second"));
        store.close();
        QVERIFY(messages.messages(0, 5).isEmpty());
        QVERIFY(store.open(1));
        other.close();
        QCOMPARE(messages.messages(0, 5).value(0).body, QString("first"));
        store.close();
        QCOMPARE(QSqlDatabase::connectionNames().size(), initial);
    }

    void deduplicationAndSummary()
    {
        LocalStore store;
        QVERIFY(store.open(3));
        auto &messages = store.messageRepo;
        auto &conversations = store.conversationRepo;
        QVERIFY(conversations.upsertConversation(0, 7, "Alice"));
        QVERIFY(messages.saveMessage(0, 7, false, "initial", 100, 1));
        QVERIFY(messages.saveMessage(0, 7, false, "recent", 200, 2));
        QVERIFY(messages.saveMessage(0, 7, false, "duplicate", 300, 1));
        QVERIFY(messages.saveMessage(0, 7, false, "older", 50, 3));
        QVERIFY(messages.saveMessage(1, 7, false, "group", 150, 1));
        const auto rows = conversations.conversations();
        QCOMPARE(rows.size(), 2);
        QCOMPARE(rows.first().peer_name, QString("Alice"));
        QCOMPARE(rows.first().last_text, QString("recent"));
        QCOMPARE(rows.first().last_time, 200);
        QCOMPARE(messages.messages(0, 7).size(), 3);
        QCOMPARE(messages.messages(1, 7).size(), 1);
        QVERIFY(conversations.deleteConversation(0, 7));
        QVERIFY(messages.messages(0, 7).isEmpty());
        QCOMPARE(conversations.conversations().size(), 1);
        QCOMPARE(messages.messages(1, 7).size(), 1);
    }

    void rollbackOnSummaryFailure()
    {
        LocalDatabase database;
        QVERIFY(database.open(":memory:"));
        MessageRepository messages(database);
        ConversationRepository conversations(database);
        QSqlQuery q(database.connection());
        QVERIFY(q.exec("CREATE TRIGGER reject_summary BEFORE INSERT ON conversations "
                       "BEGIN SELECT RAISE(ABORT, 'test rollback'); END;"));
        QVERIFY(!messages.saveOutgoing(0, 3, "failed", 1, "request"));
        QVERIFY(!messages.saveMessage(0, 3, false, "failed", 2, 5));
        QVERIFY(messages.messages(0, 3).isEmpty());
        QVERIFY(conversations.conversations().isEmpty());
        QVERIFY(q.exec("DROP TRIGGER reject_summary"));
        QVERIFY(messages.saveOutgoing(0, 3, "saved", 3, "retry"));
        QCOMPARE(messages.messages(0, 3).size(), 1);
        QVERIFY(q.exec("CREATE TRIGGER reject_delete BEFORE DELETE ON conversations "
                       "BEGIN SELECT RAISE(ABORT, 'test rollback'); END;"));
        QVERIFY(!conversations.deleteConversation(0, 3));
        QCOMPARE(messages.messages(0, 3).size(), 1);
        QCOMPARE(conversations.conversations().size(), 1);
    }

    void stateAndAttachment()
    {
        LocalStore store;
        QVERIFY(store.open(4));
        auto &repo = store.messageRepo;
        QVERIFY(repo.saveOutgoing(0, 7, R"({"id":"f1","name":"a.bin"})", 1, "req", 0, 2));
        QVERIFY(repo.markFailed("req"));
        QCOMPARE(repo.messages(0, 7).value(0).state, -1);
        QVERIFY(repo.markSent("req", 42, 10));
        QVERIFY(repo.setState(0, 42, 3));
        QVERIFY(repo.setState(0, 42, 2));
        QVERIFY(repo.markFileDownloaded("f1", "local.bin"));
        const auto m = repo.messages(0, 7).value(0);
        QCOMPARE(m.state, 3);
        QCOMPARE(m.server_id, 42);
        QCOMPARE(m.ts, 10);
        QVERIFY(m.file_downloaded);
        QCOMPARE(m.file_path, QString("local.bin"));
        QVERIFY(repo.clearFileDownloaded("f1"));
        QVERIFY(!repo.messages(0, 7).value(0).file_downloaded);
    }

    void paginationAndSearch()
    {
        LocalStore store;
        QVERIFY(store.open(5));
        auto &repo = store.messageRepo;
        for (int i = 1; i <= 6; ++i)
            QVERIFY(repo.saveMessage(0, 8, false, QString("row%1").arg(i), 100, i));
        const auto page = repo.messages(0, 8, 2);
        QCOMPARE(page.size(), 2);
        QCOMPARE(page.first().server_id, 5);
        QCOMPARE(page.last().server_id, 6);
        const auto hits = repo.searchMessages("row3");
        QCOMPARE(hits.size(), 1);
        const auto around = repo.messagesAround(0, 8, hits.first().local_id, 3);
        QCOMPARE(around.size(), 3);
        QCOMPARE(around[1].body, QString("row3"));
        QVERIFY(repo.messagesAround(1, 8, hits.first().local_id).isEmpty());
    }

    void profilesAndGroupVersions()
    {
        LocalStore store;
        QVERIFY(store.open(6));
        auto &friends = store.friendRepo;
        auto &groups = store.groupRepo;
        QVERIFY(friends.upsertUserProfiles({{8, "a", "Alice"}}));
        QVERIFY(friends.updateFriendSettings(8, "friend", true, false));
        Protocol::FriendInfo user;
        QVERIFY(store.userProfile(8, user));
        QCOMPARE(user.remark, QString("friend"));
        QVERIFY(user.muted);
        QVERIFY(groups.upsertGroups({{8, 1, "team", "pic", 2, 4}}));
        QVERIFY(groups.setGroupRemark(8, "work"));
        QVERIFY(groups.updateGroupInfo(8, "new", 2, 3, 5, "pic"));
        QCOMPARE(groups.groupRemark(8), QString("work"));
        Protocol::GroupMemberInfo member{2, "a", "Alice"};
        QVERIFY(groups.replaceGroupProfiles(8, 5, {member}));
        member.nickname = "obsolete";
        QVERIFY(groups.replaceGroupProfiles(8, 4, {member}));
        QCOMPARE(groups.groupProfileVersion(8), 5);
        QVERIFY(groups.replaceGroupProfiles(8, 6, {}));
        Protocol::GroupMemberInfo previous;
        QVERIFY(groups.groupMemberProfile(8, 2, previous));
        QCOMPARE(previous.nickname, QString("Alice"));
        QCOMPARE(groups.groupProfileVersion(8), 6);
    }

    void messageModelKeepsOnlyLocalRequests()
    {
        LocalStore store;
        QVERIFY(store.open(7));
        auto &repo = store.messageRepo;
        LocalMessage m;
        m.body = "hello";
        m.request_id = "request";
        m.sender_id = 42;
        m.ts = 1;
        m.server_id = 12;
        QVERIFY(repo.save(0, 42, m));
        m.is_self = true;
        m.server_id = 0;
        m.sender_id = 7;
        QVERIFY(repo.save(0, 42, m));
        QVERIFY(repo.markSent("request", 13, 2));
        const auto rows = repo.messages(0, 42);
        QCOMPARE(rows.size(), 2);
        QVERIFY(rows.first().request_id.isEmpty());
        QCOMPARE(rows.first().sender_id, 42);
        QCOMPARE(rows.last().server_id, 13);
        QCOMPARE(rows.last().sender_id, 7);
    }

    void preservesExistingBackup()
    {
        const auto path = data.filePath("ancient.db");
        QFile backup(path + ".bak");
        QVERIFY(backup.open(QIODevice::WriteOnly));
        QCOMPARE(backup.write("existing"), 8);
        backup.close();
        {
            auto db = QSqlDatabase::addDatabase("QSQLITE", "old_schema");
            db.setDatabaseName(path);
            QVERIFY(db.open());
            QSqlQuery q(db);
            QVERIFY(q.exec("CREATE TABLE messages(body TEXT)"));
            QVERIFY(q.exec("INSERT INTO messages VALUES('keep me')"));
        }
        QSqlDatabase::removeDatabase("old_schema");
        LocalDatabase database;
        QVERIFY(database.open(path));
        QVERIFY(backup.open(QIODevice::ReadOnly));
        QCOMPARE(backup.readAll(), QByteArray("existing"));
        const QDir dir(data.path());
        const auto copies = dir.entryList({"ancient.db.bak.*"}, QDir::Files);
        QCOMPARE(copies.size(), 1);
        {
            auto db = QSqlDatabase::addDatabase("QSQLITE", "check_backup");
            db.setDatabaseName(dir.filePath(copies.first()));
            QVERIFY(db.open());
            QSqlQuery q(db);
            QVERIFY(q.exec("SELECT body FROM messages"));
            QVERIFY(q.next());
            QCOMPARE(q.value(0).toString(), QString("keep me"));
        }
        QSqlDatabase::removeDatabase("check_backup");
    }

    void upgradeLegacyAttachment()
    {
        const auto path = data.filePath("legacy.db");
        const QString name = "legacy-fixture";
        {
            auto db = QSqlDatabase::addDatabase("QSQLITE", name);
            db.setDatabaseName(path);
            QVERIFY(db.open());
            QSqlQuery q(db);
            QVERIFY(q.exec("CREATE TABLE messages(local_id INTEGER PRIMARY KEY, peer_type INTEGER, "
                           "peer_id INTEGER, server_id INTEGER, is_self INTEGER, body TEXT, ts INTEGER, "
                           "request_id TEXT, state INTEGER, sender_name TEXT, kind INTEGER)"));
            QVERIFY(q.exec(R"(INSERT INTO messages VALUES(1,0,7,8,0,'{"id":"old"}',1,NULL,0,'A',2))"));
        }
        QSqlDatabase::removeDatabase(name);
        LocalDatabase database;
        QVERIFY(database.open(path));
        MessageRepository repo(database);
        const auto rows = repo.messages(0, 7);
        QCOMPARE(rows.size(), 1);
        QCOMPARE(rows.first().file_id, QString("old"));
        QVERIFY(repo.markFileDownloaded("old", "download.bin"));
        QVERIFY(database.open(path));
        QVERIFY(repo.messages(0, 7).value(0).file_downloaded);
    }
};

QTEST_GUILESS_MAIN(LocalStoreTest)
#include "localstoretest.moc"
