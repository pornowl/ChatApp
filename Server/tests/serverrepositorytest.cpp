#include "serverdatabase.h"
#include "messagestore.h"
#include "repositories/userrepository.h"
#include "repositories/friendrepository.h"
#include "repositories/grouprepository.h"
#include "repositories/groupmessagerepository.h"
#include "repositories/filerepository.h"

#include <QSqlDatabase>
#include <QSqlQuery>
#include <QtTest>

class ServerRepositoryTest : public QObject
{
    Q_OBJECT
    using Created = UserRepository::CreateResult;
    using Reply = GroupRepository::ReplyResult;

    Created addUser(const QString &name)
    {
        return UserRepository::create(name, "stored", name, "avatar", "salt", 120000);
    }

private slots:
    void init()
    {
        auto db = QSqlDatabase::addDatabase("QSQLITE");
        db.setDatabaseName(":memory:");
        QVERIFY(db.open());
        QVERIFY(ServerDatabase::initializeSchema());
        QCOMPARE(addUser("alice"), Created::Created);
        QCOMPARE(addUser("bob"), Created::Created);
    }

    void cleanup()
    {
        QSqlDatabase::removeDatabase(QSqlDatabase::defaultConnection);
    }

    void registrationAndProfile()
    {
        QCOMPARE(addUser("alice"), Created::Duplicate);
        const auto user = UserRepository::loginRecord("alice");
        QVERIFY(user && user->id == 1);
        QCOMPARE(user->salt, QString("salt"));
        QCOMPARE(user->iterations, 120000);
        QVERIFY(FriendRepository::areFriends(1, 1));
        QVERIFY(UserRepository::accountTaken("bob", 1));
        QVERIFY(UserRepository::updateProfile(1, {"alice2", "Alice", "new-avatar", "hello"}));
        const auto profile = UserRepository::profile(1);
        QVERIFY(profile);
        QCOMPARE(profile->signature, QString("hello"));
        QCOMPARE(profile->avatar, QString("new-avatar"));
        QCOMPARE(UserRepository::account(1).value_or(""), QString("alice2"));
        QVERIFY(!UserRepository::accountExists("alice").value_or(true));
    }

    void registrationRollback()
    {
        QSqlQuery q;
        QVERIFY(q.exec("CREATE TRIGGER reject_salt BEFORE INSERT ON user_password_salts "
                       "BEGIN SELECT RAISE(ABORT,'salt failure'); END"));
        QCOMPARE(addUser("carol"), Created::Failed);
        QVERIFY(!UserRepository::accountExists("carol").value_or(true));
    }

    void friendRequestLifecycle()
    {
        QVERIFY(FriendRepository::createRequest(1, 2, 10, "hello"));
        QVERIFY(FriendRepository::createRequest(2, 1, 11, "hi"));
        QCOMPARE(FriendRepository::pendingRequests(2).size(), 1);
        const auto candidates = FriendRepository::search(1, "BOB");
        QCOMPARE(candidates.size(), 1);
        QVERIFY(candidates.first().requested);
        QVERIFY(FriendRepository::reply(1, 2, true));
        QVERIFY(!FriendRepository::hasPendingRequest(2, 1));
        QVERIFY(FriendRepository::areFriends(2, 1));
        QVERIFY(FriendRepository::updateSettings(1, {2, "B", true, true}));
        const auto peer = FriendRepository::profile(1, 2);
        QVERIFY(peer && peer->blocked && peer->muted && peer->remark == "B");
        const auto friends = FriendRepository::list(1);
        QVERIFY(friends && friends->size() == 2);
        QVERIFY(FriendRepository::remove(1, 2));
        QVERIFY(!FriendRepository::reply(1, 2, true));
        QVERIFY(!FriendRepository::areFriends(1, 2));
        QVERIFY(!FriendRepository::areFriends(2, 1));
    }

    void friendRequestRollback()
    {
        QVERIFY(FriendRepository::createRequest(1, 2, 10, "hi"));
        QSqlQuery q;
        QVERIFY(q.exec("CREATE TRIGGER reject_friend BEFORE INSERT ON friends "
                       "WHEN NEW.user_id=1 BEGIN SELECT RAISE(ABORT,'friend failure'); END"));
        QVERIFY(!FriendRepository::reply(1, 2, true));
        QVERIFY(FriendRepository::hasPendingRequest(1, 2));
        QVERIFY(!FriendRepository::areFriends(2, 1));
    }

    void groupLifecycle()
    {
        QVERIFY(GroupRepository::create(9, "Team", "avatar", 1, 1));
        QVERIFY(!GroupRepository::create(9, "Other", "avatar", 2, 2));
        QVERIFY(GroupRepository::isGroupMember(9, 1));
        QVERIFY(GroupRepository::createRequest(9, 2, "join", 3));
        QCOMPARE(GroupRepository::pendingRequests(1).size(), 1);
        QCOMPARE(GroupRepository::reply(9, 2, true, 4), Reply::Applied);
        QCOMPARE(GroupRepository::reply(9, 2, true, 5), Reply::AlreadyHandled);
        QCOMPARE(GroupRepository::groupMemberCount(9), 2);
        QVERIFY(GroupRepository::setNickname(9, 2, "Bee", 6));
        QVERIFY(GroupRepository::nicknameTaken(9, 1, "bee"));
        QCOMPARE(GroupRepository::groupNickname(9, 2), QString("Bee"));
        QCOMPARE(UserRepository::relatedUserIds(1), QList<qint64>{2});
        QVERIFY(GroupRepository::rename(9, "Chat", "picture"));
        QVERIFY(GroupRepository::transferOwner(9, 1, 2));
        QCOMPARE(GroupRepository::groupOwnerId(9), 2);
        Protocol::GroupMemberListResult members;
        QVERIFY(GroupRepository::buildGroupMemberList(9, members));
        QCOMPARE(members.members.size(), 2);
        QCOMPARE(members.members.first().user_id, 2);
        QCOMPARE(GroupRepository::buildGroupLists({1, 2}).size(), 2);
        QVERIFY(GroupRepository::removeMember(9, 1));
        QVERIFY(GroupRepository::dissolve(9));
        QVERIFY(!GroupRepository::summary(9));
        QVERIFY(GroupRepository::groupsForUser(2).isEmpty());
    }

    void offlineDeliveryAndPagination()
    {
        QVERIFY(GroupRepository::create(9, "Team", "avatar", 1, 1));
        const auto first = GroupMessageRepository::save(9, 1, "before", 0, 2, {1});
        QVERIFY(first > 0);
        QVERIFY(GroupRepository::invite(9, 2, 3));
        for (int i = 0; i < 201; ++i)
            QVERIFY(GroupMessageRepository::save(9, 1, "after", 0, i + 4, {1}) > first);
        const auto cursors = GroupMessageRepository::cursors(2);
        QCOMPARE(cursors.size(), 1);
        QCOMPARE(cursors.first().last_msg_id, first);
        const auto batch = GroupMessageRepository::after(9, first);
        QCOMPARE(batch.size(), 200);
        const auto last = batch.last().msg_id;
        QVERIFY(GroupMessageRepository::advance(9, 2, last));
        QVERIFY(GroupMessageRepository::advance(9, 2, first));
        QCOMPARE(GroupMessageRepository::cursors(2).value(0).last_msg_id, last);
        QCOMPARE(GroupMessageRepository::after(9, last).size(), 1);
        QVERIFY(GroupMessageRepository::cursors(1).value(0).last_msg_id > last);
    }

    void messageRollback()
    {
        QVERIFY(GroupRepository::create(9, "Team", "avatar", 1, 1));
        QSqlQuery q;
        QVERIFY(q.exec("CREATE TRIGGER reject_cursor BEFORE UPDATE ON group_members "
                       "BEGIN SELECT RAISE(ABORT,'cursor failure'); END"));
        QCOMPARE(GroupMessageRepository::save(9, 1, "hello", 0, 2, {1}), 0);
        QVERIFY(GroupMessageRepository::after(9, 0).isEmpty());
    }

    void fileVisibility()
    {
        QVERIFY(FileRepository::create("doc", 1, "hello.txt", 20, 1));
        QVERIFY(FileRepository::canDownload("doc", 1));
        QVERIFY(!FileRepository::canDownload("doc", 2));
        const auto id = MessageStore::save(1, 2, "doc", 2, 2);
        QVERIFY(id > 0);
        QCOMPARE(MessageStore::senderId(id), 1);
        QVERIFY(FileRepository::canDownload("doc", 2));
        QVERIFY(GroupRepository::create(9, "Team", "avatar", 1, 1));
        QVERIFY(GroupRepository::invite(9, 2, 3));
        QVERIFY(FileRepository::create("photo", 1, "pic.png", 30, 3));
        QVERIFY(GroupMessageRepository::save(9, 1, "photo", 2, 4, {1}) > 0);
        QVERIFY(FileRepository::canDownload("photo", 2));
        QVERIFY(GroupRepository::removeMember(9, 2));
        QVERIFY(!FileRepository::canDownload("photo", 2));
    }
};

QTEST_GUILESS_MAIN(ServerRepositoryTest)
#include "serverrepositorytest.moc"
