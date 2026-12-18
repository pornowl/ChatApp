#include "localstore.h"
#include "serverdatabase.h"

#include <QSqlError>
#include <QSqlQuery>
#include <QtTest>

namespace {
QVariant scalar(const QSqlDatabase &db, const QString &sql)
{
    QSqlQuery q(db);
    if (!q.exec(sql) || !q.next())
        return {};
    return q.value(0);
}

struct Connection {
    QString name = QUuid::createUuid().toString();
    QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", name);
    explicit Connection(const QString &path) { db.setDatabaseName(path); }
    ~Connection()
    {
        db = {};
        QSqlDatabase::removeDatabase(name);
    }
};

void closeServer()
{
    if (QSqlDatabase::contains()) {
        QSqlDatabase::database(QSqlDatabase::defaultConnection, false).close();
        QSqlDatabase::removeDatabase(QSqlDatabase::defaultConnection);
    }
}
}

class DatabaseRecoveryTest : public QObject
{
    Q_OBJECT
    QTemporaryDir root{"recovery-XXXXXX"};
    QString dir;
private slots:
    void init()
    {
        QVERIFY(root.isValid());
        dir = QFileInfo(root.filePath(QTest::currentTestFunction())).absoluteFilePath();
        QVERIFY(QDir().mkpath(dir));
        QVERIFY(qputenv("MYCHAT_DATA_DIR", dir.toLocal8Bit()));
    }

    void cleanup() { closeServer(); }

    void accountSwitch()
    {
        LocalStore store;
        QVERIFY(store.open(1));
        QVERIFY(store.saveMessage(0, 8, false, "first", 1, 77, {}, 0, 2, 8));
        QVERIFY(store.saveMessage(1, 8, false, "group", 2, 77, {}, 0, 2, 8));
        QVERIFY(store.messageRepo.markConversationRead(0, 8));
        QVERIFY(store.saveOutgoing(0, 8, "queued", 3, "req"));
        QVERIFY(store.open(2));
        QVERIFY(store.conversationRepo.conversations().isEmpty());
        QVERIFY(store.messageRepo.pendingReads().isEmpty());
        QVERIFY(store.messageRepo.pendingOutgoing().isEmpty());
        QVERIFY(store.saveMessage(0, 8, false, "second", 1, 77, {}, 0, 2, 8));
        store.close();
        QVERIFY(store.open(1));
        QCOMPARE(store.messages(0, 8).size(), 2);
        QCOMPARE(store.messages(0, 8).first().body, "first");
        QCOMPARE(store.messageRepo.unreadCount(1, 8), 1);
        QCOMPARE(store.messageRepo.pendingReads(), QList<qint64>{77});
        QCOMPARE(store.messageRepo.pendingOutgoing().size(), 1);
        QVERIFY(store.open(2));
        QCOMPARE(store.messages(0, 8).size(), 1);
        QCOMPARE(store.messages(0, 8).first().body, "second");
        QCOMPARE(store.messageRepo.unreadCount(0, 8), 1);
    }

    void interruptedWrite()
    {
        LocalDatabase db;
        QVERIFY(db.open(dir + "/account.db"));
        MessageRepository repo(db);
        QSqlQuery q(db.connection());
        QVERIFY(repo.saveMessage(0, 8, false, "first", 1, 1, {}, 0, 2, 8));
        QVERIFY(q.exec("CREATE TRIGGER fail_summary BEFORE UPDATE OF last_text ON conversations "
                       "BEGIN SELECT RAISE(FAIL,'summary unavailable'); END"));
        auto save = [&] { return repo.saveMessage(0, 8, false, "next", 2, 2, {}, 0, 2, 8); };
        QVERIFY(!save());
        QCOMPARE(repo.messages(0, 8).size(), 1);
        QCOMPARE(repo.unreadCount(0, 8), 1);
        QCOMPARE(scalar(db.connection(), "SELECT last_text FROM conversations").toString(), "first");
        QVERIFY(q.exec("DROP TRIGGER fail_summary"));
        QVERIFY(save());
        QCOMPARE(repo.unreadCount(0, 8), 2);
        QVERIFY(q.exec("PRAGMA query_only=ON"));
        QVERIFY(!repo.markConversationRead(0, 8));
        QVERIFY(repo.pendingReads().isEmpty());
        QCOMPARE(repo.unreadCount(0, 8), 2);
        QVERIFY(q.exec("PRAGMA query_only=OFF"));
        QVERIFY(repo.markConversationRead(0, 8));
        QCOMPARE(repo.unreadCount(0, 8), 0);
        QCOMPARE(repo.pendingReads(), QList<qint64>({1, 2}));
        QCOMPARE(scalar(db.connection(), "PRAGMA integrity_check").toString(), "ok");
    }

    void migrateReadProgress()
    {
        const auto path = dir + "/account.db";
        {
            Connection seed(path);
            QVERIFY(seed.db.open());
            QSqlQuery q(seed.db);
            QVERIFY(q.exec("CREATE TABLE messages(local_id INTEGER PRIMARY KEY AUTOINCREMENT,"
                           "peer_type INTEGER, peer_id INTEGER, server_id INTEGER, is_self INTEGER,"
                           "body TEXT, ts INTEGER, request_id TEXT, state INTEGER, sender_name TEXT, kind INTEGER)"));
            QVERIFY(q.exec("INSERT INTO messages VALUES (1,0,8,1,0,'read',1,NULL,3,'',0),"
                           "(2,0,8,2,0,'unread',2,NULL,2,'',0)"));
        }
        for (int i = 0; i < 2; ++i) {
            LocalDatabase db;
            QVERIFY(db.open(path));
            MessageRepository repo(db);
            QCOMPARE(repo.messages(0, 8).size(), 2);
            QCOMPARE(repo.unreadCount(0, 8), 1);
            QCOMPARE(repo.unreadIds(0, 8), QList<qint64>{2});
            QCOMPARE(scalar(db.connection(), "SELECT last_read_local_id FROM conversations").toInt(), 1);
            QVERIFY(!QFile::exists(path + ".bak"));
        }
    }

    void damagedFile()
    {
        QFile file(dir + "/account.db");
        LocalDatabase db;
        QVERIFY(db.open(file.fileName()));
        QVERIFY(MessageRepository(db).saveOutgoing(0, 8, "queued", 1, "req"));
        db.close();
        const auto backup = dir + "/snapshot.db";
        QVERIFY(file.copy(backup));
        const QByteArray damage(512, 'x');
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(damage), damage.size());
        file.close();
        QVERIFY(!db.open(file.fileName()));
        db.close();
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), damage);
        file.close();
        QVERIFY(file.rename(dir + "/damaged.db"));
        QVERIFY(QFile::rename(backup, dir + "/account.db"));
        QVERIFY(db.open(dir + "/account.db"));
        QCOMPARE(MessageRepository(db).pendingOutgoing().size(), 1);
    }

    void lockedServer()
    {
        const auto path = dir + "/chatserver.db";
        {
            Connection blocker(path);
            QVERIFY(blocker.db.open());
            QVERIFY(ServerDatabase::open(dir));
            QSqlQuery q;
            QVERIFY(q.exec("PRAGMA busy_timeout=50"));
            QSqlQuery lock(blocker.db);
            QVERIFY(lock.exec("BEGIN IMMEDIATE"));
            const auto sql = QStringLiteral("INSERT INTO users(account,password) VALUES ('sample','fixture')");
            QVERIFY(!q.exec(sql));
            QCOMPARE(q.lastError().nativeErrorCode(), "5");
            QVERIFY(lock.exec("ROLLBACK"));
            QVERIFY(q.exec(sql));
        }
        closeServer();
        QVERIFY(ServerDatabase::open(dir));
        const auto db = QSqlDatabase::database();
        QCOMPARE(scalar(db, "SELECT count(*) FROM users WHERE account='sample'").toInt(), 1);
        QCOMPARE(scalar(db, "PRAGMA integrity_check").toString(), "ok");
        QSqlQuery check(db);
        QVERIFY(check.exec("PRAGMA foreign_key_check"));
        QVERIFY(!check.next());
    }

    void activeLegacyDatabase()
    {
        const auto path = dir + "/chatserver.db";
        {
            Connection writer(path);
            QVERIFY(writer.db.open());
            QCOMPARE(scalar(writer.db, "PRAGMA journal_mode=WAL").toString(), "wal");
            QSqlQuery q(writer.db);
            QVERIFY(q.exec("CREATE TABLE users(user_id INTEGER PRIMARY KEY, account TEXT)"));
            QVERIFY(q.exec("INSERT INTO users VALUES(1,'legacy')"));
            QVERIFY(QFile::exists(path + "-wal"));
            QVERIFY(!ServerDatabase::open(dir));
            QVERIFY(!QFile::exists(path + ".bak"));
            QCOMPARE(scalar(writer.db, "SELECT account FROM users").toString(), "legacy");
        }
        QVERIFY(ServerDatabase::open(dir));
        Connection saved(path + ".bak");
        QVERIFY(saved.db.open());
        QCOMPARE(scalar(saved.db, "SELECT account FROM users").toString(), "legacy");
    }

    void preservePreviousBackup()
    {
        const auto path = dir + "/chatserver.db";
        {
            Connection seed(path);
            QVERIFY(seed.db.open());
            QSqlQuery q(seed.db);
            QVERIFY(q.exec("CREATE TABLE users(user_id INTEGER PRIMARY KEY, account TEXT)"));
            QVERIFY(q.exec("INSERT INTO users VALUES(1,'legacy')"));
        }
        QFile previous(path + ".bak");
        QVERIFY(previous.open(QIODevice::NewOnly | QIODevice::WriteOnly));
        QCOMPARE(previous.write("previous"), 8);
        previous.close();
        QVERIFY(ServerDatabase::open(dir));
        QVERIFY(previous.open(QIODevice::ReadOnly));
        QCOMPARE(previous.read(8), QByteArray("previous"));
        auto backups = QDir(dir).entryList({"chatserver.db.bak.*"}, QDir::Files);
        QCOMPARE(backups.size(), 1);
        Connection saved(dir + "/" + backups.first());
        QVERIFY(saved.db.open());
        QCOMPARE(scalar(saved.db, "SELECT account FROM users").toString(), "legacy");
        QCOMPARE(scalar(QSqlDatabase::database(), "PRAGMA integrity_check").toString(), "ok");
    }
};

QTEST_GUILESS_MAIN(DatabaseRecoveryTest)
#include "databaserecoverytest.moc"
