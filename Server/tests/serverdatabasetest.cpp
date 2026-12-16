#include "serverdatabase.h"
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QtTest>

class ServerDatabaseTest : public QObject
{
    Q_OBJECT
private slots:
    void init()
    {
        auto db = QSqlDatabase::addDatabase("QSQLITE");
        db.setDatabaseName(":memory:");
        QVERIFY(db.open());
    }

    void cleanup()
    {
        QSqlDatabase::removeDatabase(QSqlDatabase::defaultConnection);
    }

    void createsSchema()
    {
        QVERIFY(ServerDatabase::initializeSchema());
        const auto tables = QSqlDatabase::database().tables();
        for (auto name : {"users", "user_password_salts", "friends", "friend_requests",
                          "messages", "groups", "group_members", "group_member_nicknames",
                          "group_requests", "group_messages", "files", "auth_tokens"})
            QVERIFY2(tables.contains(name), name);

        QSqlQuery query;
        QVERIFY(query.exec("PRAGMA foreign_keys"));
        QVERIFY(query.next());
        QCOMPARE(query.value(0).toInt(), 1);
        QVERIFY(query.exec("SELECT 1 FROM sqlite_master WHERE type='index' AND name='idx_gmsg_group'"));
        QVERIFY(query.next());
    }

    void repeatInitializationPreservesData()
    {
        QVERIFY(ServerDatabase::initializeSchema());
        QSqlQuery query;
        QVERIFY(query.exec("INSERT INTO users(account, password, nickname) VALUES('alice', 'test', 'Alice')"));
        QVERIFY(ServerDatabase::initializeSchema());
        QVERIFY(query.exec("SELECT nickname FROM users WHERE account='alice'"));
        QVERIFY(query.next());
        QCOMPARE(query.value(0).toString(), QString("Alice"));
    }
};

QTEST_GUILESS_MAIN(ServerDatabaseTest)
#include "serverdatabasetest.moc"
