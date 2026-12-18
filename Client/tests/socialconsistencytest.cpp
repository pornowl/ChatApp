#include "chatscenariofixture.h"
#include "presenters/contactpresenter.h"
#include "presenters/grouppresenter.h"
#include "services/messageservice.h"
#include "ui/windows/mainwindow.h"
#include "ui/windows/detailpagecontroller.h"
#include <QSqlQuery>
#include <memory>

namespace {
struct User : Peer {
    LocalStore store;
    std::unique_ptr<ContactPresenter> contacts;
    std::unique_ptr<GroupPresenter> groups;
    std::unique_ptr<MessageService> messages;
    QStringList errors;

    qint64 id() const { return info.uid; }
    auto panel() const { return contacts->panel(*groups); }

    void bind()
    {
        QVERIFY(store.open(id()));
        auto sender = [this](Type t, const QJsonObject &data) { return send(t, data); };
        contacts = std::make_unique<ContactPresenter>(store, id(), sender);
        groups = std::make_unique<GroupPresenter>(store, id(), sender);
        messages = std::make_unique<MessageService>(id(), store);
        subscribe(contacts.get());
        subscribe(groups.get());
        subscribe(messages.get());
        QObject::connect(messages.get(), &MessageService::sendRequested, &client, &ChatClient::sendMessage);
    }

    template<class T>
    void subscribe(T *receiver)
    {
        QObject::connect(&client, &ChatClient::messageReceived, receiver, &T::handleMessage);
        QObject::connect(receiver, &T::storageError, receiver, [this](const QString &e) { errors.append(e); });
    }

    void refresh()
    {
        inbox.clear();
        contacts->refresh();
        groups->refresh(true);
        contacts->refreshRequests();
        groups->refreshRequests();
        QTRY_VERIFY(!last(Type::Friend_list).isEmpty());
        QTRY_VERIFY(!last(Type::Group_list_result).isEmpty());
        QTRY_VERIFY(!last(Type::Friend_request_list_result).isEmpty());
        QTRY_VERIFY(!last(Type::Group_request_list_result).isEmpty());
    }

    void offline()
    {
        client.closeConnection();
        QTRY_COMPARE(client.state(), QAbstractSocket::UnconnectedState);
        client.clearSession();
    }

    void operation(Type t, const QJsonObject &data, bool expected)
    {
        const auto key = send(t, data);
        QVERIFY(!key.isEmpty());
        auto response = [&]() -> std::optional<Protocol::OperationResult> {
            for (const auto &frame : std::as_const(inbox))
                if (frame.type == Type::Operation_result && frame.request_id == key)
                    return Protocol::OperationResult::fromJson(frame.data);
            return {};
        };
        QTRY_VERIFY(response().has_value());
        QCOMPARE(response()->ok, expected);
    }

    Protocol::GroupMemberInfo member(qint64 group, qint64 uid)
    {
        Protocol::GroupMemberInfo m;
        store.groupRepo.groupMemberProfile(group, uid, m);
        return m;
    }
};
}

class SocialConsistencyTest : public ChatScenarioFixture
{
    Q_OBJECT
    QSqlDatabase database;

    qint64 scalar(const QString &statement, const QVariantList &args)
    {
        QSqlQuery q(database);
        if (!q.prepare(statement)) return -1;
        for (const auto &arg : args) q.addBindValue(arg);
        return q.exec() && q.next() ? q.value(0).toLongLong() : -1;
    }

    qint64 friendships(const User &a, const User &b)
    {
        return scalar("SELECT count(*) FROM friends WHERE (user_id=? AND friend_id=?) "
                      "OR (user_id=? AND friend_id=?)", {a.id(), b.id(), b.id(), a.id()});
    }

    qint64 members(qint64 group)
    {
        return scalar("SELECT count(*) FROM group_members WHERE group_id=?", {group});
    }

    void prepare(const QString &prefix, std::initializer_list<User *> people)
    {
        int index = 0;
        for (auto *u : people) {
            signIn(*u, prefix + QString::number(++index));
            if (QTest::currentTestFailed()) return;
            u->bind();
            u->refresh();
        }
    }

    void reconnect(User &u)
    {
        const auto account = u.info.account;
        signIn(u, account, false);
        if (!QTest::currentTestFailed()) u.refresh();
    }

    void createPair(User &a, User &b, qint64 &group)
    {
        addFriend(a, b);
        a.groups->create("Project", "01.png");
        QTRY_COMPARE(a.groups->order().size(), 1);
        group = a.groups->order().first();
        QVERIFY(group > 0);
        a.groups->invite(group, {b.id()}, a.info.nickname);
        QTRY_VERIFY(!a.groups->inviting());
        QTRY_VERIFY(b.groups->order().contains(group));
        QTRY_COMPARE(b.member(group, a.id()).is_owner, true);
        QCOMPARE(members(group), 2);
    }

private slots:
    void initTestCase()
    {
        setupScenario();
        database = QSqlDatabase::addDatabase("QSQLITE", "social-check");
        database.setDatabaseName(dir.filePath("chatserver.db"));
        database.setConnectOptions("QSQLITE_OPEN_READONLY");
        QVERIFY(database.open());
    }

    void cleanupTestCase()
    {
        database.close();
        database = {};
        QSqlDatabase::removeDatabase("social-check");
        stopHost();
    }

    void offlineRequestAndReapply()
    {
        User a, b;
        prepare("apply", {&a, &b});
        if (QTest::currentTestFailed()) return;
        b.offline();
        const auto request = Protocol::FriendRequestMsg{b.id(), "hello"}.toJson();
        a.operation(Type::Friend_request, request, true);
        a.operation(Type::Friend_request, request, false);
        reconnect(b);
        QCOMPARE(b.panel().friendRequests.size(), 1);
        QCOMPARE(b.panel().friendRequests.first().from_id, a.id());
        b.contacts->reply(a.id(), false);
        QTRY_COMPARE(scalar("SELECT count(*) FROM friend_requests WHERE from_id=? AND status=0", {a.id()}), 0);
        QCOMPARE(friendships(a, b), 0);
        addFriend(a, b);
        QCOMPARE(friendships(a, b), 2);
        QCOMPARE(a.contacts->inviteCandidates().size(), 1);
        QCOMPARE(b.contacts->inviteCandidates().size(), 1);
        a.operation(Type::Friend_request, request, false);
        QVERIFY(b.panel().friendRequests.isEmpty());
    }

    void crossedFriendRequests()
    {
        User a, b;
        prepare("cross", {&a, &b});
        if (QTest::currentTestFailed()) return;
        a.send(Type::Friend_request, Protocol::FriendRequestMsg{b.id(), "A"}.toJson());
        b.send(Type::Friend_request, Protocol::FriendRequestMsg{a.id(), "B"}.toJson());
        QTRY_COMPARE(a.panel().friendRequests.size(), 1);
        QTRY_COMPARE(b.panel().friendRequests.size(), 1);
        b.contacts->reply(a.id(), true);
        QTRY_COMPARE(a.contacts->inviteCandidates().size(), 1);
        QTRY_COMPARE(b.contacts->inviteCandidates().size(), 1);
        QCOMPARE(friendships(a, b), 2);
        QCOMPARE(scalar("SELECT count(*) FROM friend_requests WHERE from_id IN (?,?) AND status=0",
                        {a.id(), b.id()}), 0);
        QVERIFY(a.panel().friendRequests.isEmpty());
        QVERIFY(b.panel().friendRequests.isEmpty());
    }

    void settingsAndBlock()
    {
        User a, b;
        prepare("block", {&a, &b});
        if (QTest::currentTestFailed()) return;
        addFriend(a, b);
        a.contacts->settings(b.id(), "同事", true, true);
        QTRY_VERIFY(a.contacts->profile(b.id()).blocked);
        a.offline();
        reconnect(a);
        const auto f = a.contacts->profile(b.id());
        QCOMPARE(f.remark, QStringLiteral("同事"));
        QVERIFY(f.muted && f.blocked);
        Protocol::FriendInfo local;
        QVERIFY(a.store.friendRepo.userProfile(b.id(), local));
        QVERIFY(local.muted && local.blocked && local.remark == f.remark);
        b.refresh();
        const auto reverse = b.contacts->profile(a.id());
        QVERIFY(!reverse.blocked && !reverse.muted && reverse.remark.isEmpty());
        a.operation(Type::Single_chat, Protocol::SingleChatRequest{b.id(), "blocked-a"}.toJson(), false);
        b.operation(Type::Single_chat, Protocol::SingleChatRequest{a.id(), "blocked-b"}.toJson(), false);
        QCOMPARE(scalar("SELECT count(*) FROM messages WHERE from_id IN (?,?)", {a.id(), b.id()}), 0);
        a.contacts->settings(b.id(), "同事", true, false);
        QTRY_VERIFY(!a.contacts->profile(b.id()).blocked);
        b.send(Type::Single_chat, Protocol::SingleChatRequest{a.id(), "unblocked"}.toJson());
        QTRY_COMPARE(a.store.messageRepo.messages(0, b.id()).size(), 1);
        QVERIFY(a.contacts->profile(b.id()).muted);
        QVERIFY(a.errors.isEmpty() && b.errors.isEmpty());
    }

    void deleteAndRestoreFriendship()
    {
        User a, b;
        prepare("delete", {&a, &b});
        if (QTest::currentTestFailed()) return;
        addFriend(a, b);
        QVERIFY(a.messages->send(MessageService::ContactType::Friend, b.id(), "history", 0));
        QTRY_COMPARE(b.store.messageRepo.messages(0, a.id()).size(), 1);
        a.contacts->remove(b.id());
        QTRY_VERIFY(!a.contacts->friends().contains(b.id()));
        QCOMPARE(friendships(a, b), 0);
        b.operation(Type::Single_chat, Protocol::SingleChatRequest{a.id(), "removed"}.toJson(), false);
        // 约定删除只通知发起人，另一端刷新后同步。
        b.refresh();
        QVERIFY(!b.contacts->friends().contains(a.id()));
        QVERIFY(a.contacts->inviteCandidates().isEmpty() && b.contacts->inviteCandidates().isEmpty());
        QCOMPARE(a.store.messageRepo.messages(0, b.id()).size(), 1);
        QCOMPARE(b.store.messageRepo.messages(0, a.id()).size(), 1);
        addFriend(b, a);
        QCOMPARE(friendships(a, b), 2);
        QCOMPARE(a.contacts->inviteCandidates().size(), 1);
        QCOMPARE(b.contacts->inviteCandidates().size(), 1);
    }

    void memberInviteWithOfflineOwner()
    {
        User a, b, c;
        prepare("invite", {&a, &b, &c});
        if (QTest::currentTestFailed()) return;
        qint64 group = 0;
        createPair(a, b, group);
        addFriend(b, c);
        a.offline();
        b.groups->invite(group, {c.id()}, b.info.nickname);
        QTRY_VERIFY(!b.groups->inviting());
        const auto result = Protocol::GroupInviteResult::fromJson(b.last(Type::Group_invite_result));
        QVERIFY(result && result->ok && !result->added);
        b.groups->invite(group, {c.id()}, b.info.nickname);
        QTRY_VERIFY(!b.groups->inviting());
        const auto duplicate = Protocol::GroupInviteResult::fromJson(b.last(Type::Group_invite_result));
        QVERIFY(duplicate && !duplicate->ok);
        QCOMPARE(members(group), 2);
        reconnect(a);
        QCOMPARE(a.panel().groupRequests.size(), 1);
        QCOMPARE(a.panel().groupRequests.first().from_id, c.id());
        a.groups->reply(group, c.id(), false);
        QTRY_COMPARE(scalar("SELECT count(*) FROM group_requests WHERE group_id=? AND status=0", {group}), 0);
        QCOMPARE(members(group), 2);
        QVERIFY(c.groups->order().isEmpty());
        b.groups->invite(group, {c.id()}, b.info.nickname);
        QTRY_VERIFY(!b.groups->inviting());
        QTRY_COMPARE(a.panel().groupRequests.size(), 1);
        a.groups->reply(group, c.id(), true);
        QTRY_COMPARE(c.groups->info(group).member_count, 3);
        QTRY_COMPARE(b.groups->info(group).member_count, 3);
        QTRY_COMPARE(a.groups->info(group).member_count, 3);
        QCOMPARE(members(group), 3);
        QVERIFY(a.panel().groupRequests.isEmpty());
        QVERIFY(a.errors.isEmpty() && b.errors.isEmpty() && c.errors.isEmpty());
    }

    void ownerTransferAndPendingApproval()
    {
        User a, b, c;
        prepare("transfer", {&a, &b, &c});
        if (QTest::currentTestFailed()) return;
        qint64 group = 0;
        createPair(a, b, group);
        a.groups->leave(group);
        QTRY_VERIFY(!a.last(Type::Group_leave_result).isEmpty());
        QVERIFY(!a.last(Type::Group_leave_result)[Field::RES].toBool());
        addFriend(b, c);
        b.groups->invite(group, {c.id()}, b.info.nickname);
        QTRY_VERIFY(!b.groups->inviting());
        QTRY_COMPARE(a.panel().groupRequests.size(), 1);
        a.groups->transfer(group, b.id());
        QTRY_COMPARE(b.panel().groupRequests.size(), 1);
        QTRY_VERIFY(a.panel().groupRequests.isEmpty());
        QCOMPARE(scalar("SELECT owner_id FROM groups WHERE group_id=?", {group}), b.id());
        QCOMPARE(b.groups->info(group).owner_id, b.id());
        QTRY_COMPARE(a.groups->info(group).owner_id, b.id());
        QVERIFY(!a.member(group, a.id()).is_owner && b.member(group, b.id()).is_owner);
        a.groups->dissolve(group);
        QTRY_VERIFY(!a.last(Type::Group_dissolve_result).isEmpty());
        QVERIFY(!a.last(Type::Group_dissolve_result)[Field::RES].toBool());
        QCOMPARE(members(group), 2);
        b.groups->reply(group, c.id(), true);
        QTRY_COMPARE(c.groups->info(group).owner_id, b.id());
        QTRY_COMPARE(c.groups->info(group).member_count, 3);
        a.groups->leave(group);
        QTRY_VERIFY(!a.groups->order().contains(group));
        QTRY_COMPARE(b.groups->info(group).member_count, 2);
        QCOMPARE(members(group), 2);
    }

    void profileBroadcastAndPresence()
    {
        User a, b;
        prepare("identity", {&a, &b});
        if (QTest::currentTestFailed()) return;
        qint64 group = 0;
        createPair(a, b, group);
        b.contacts->settings(a.id(), "Team lead", true, false);
        QTRY_COMPARE(b.contacts->profile(a.id()).remark, QString("Team lead"));
        const int previous = b.store.groupRepo.groupProfileVersion(group);
        a.contacts->updateSelf("Alice", a.info.account, "hello", "02.png");
        QTRY_COMPARE(b.contacts->profile(a.id()).nickname, QString("Alice"));
        QTRY_VERIFY(b.store.groupRepo.groupProfileVersion(group) > previous);
        const auto updated = b.contacts->profile(a.id());
        QCOMPARE(updated.signature, QString("hello"));
        QCOMPARE(updated.avatar, QString("02.png"));
        QVERIFY(updated.muted && updated.remark == "Team lead");
        QCOMPARE(b.member(group, a.id()).nickname, QString("Alice"));
        QCOMPARE(b.member(group, a.id()).avatar, QString("02.png"));
        QVERIFY(b.contacts->online(a.id()));
        a.offline();
        QTRY_VERIFY(!b.contacts->online(a.id()));
        reconnect(a);
        QTRY_VERIFY(b.contacts->online(a.id()));
        QCOMPARE(a.info.nickname, QString("Alice"));
        QVERIFY(a.errors.isEmpty() && b.errors.isEmpty());
    }

    void groupProfileAndLocalRemark()
    {
        User a, b;
        prepare("profile", {&a, &b});
        if (QTest::currentTestFailed()) return;
        qint64 group = 0;
        createPair(a, b, group);
        QVERIFY(b.groups->setRemark(group, "Local"));
        b.groups->rename(group, "Ignored", "02.png");
        QTRY_VERIFY(!b.last(Type::Group_rename_result).isEmpty());
        QVERIFY(!b.last(Type::Group_rename_result)[Field::RES].toBool());
        QCOMPARE(a.groups->name(group), QString("Project"));
        b.groups->setNickname(group, "Beta", b.info.nickname, {});
        QTRY_COMPARE(a.member(group, b.id()).group_nickname, QString("Beta"));
        QSignalSpy conflict(a.groups.get(), &GroupPresenter::nicknameError);
        a.groups->setNickname(group, "beta", a.info.nickname, {});
        QTRY_COMPARE(conflict.size(), 1);
        QCOMPARE(scalar("SELECT count(*) FROM group_member_nicknames WHERE group_id=?", {group}), 1);
        b.offline();
        a.groups->rename(group, "Renamed", "02.png");
        QTRY_COMPARE(a.groups->name(group), QString("Renamed"));
        reconnect(b);
        QCOMPARE(b.groups->name(group), QString("Renamed"));
        QCOMPARE(b.groups->avatar(group), QString("02.png"));
        QCOMPARE(b.groups->displayName(group), QString("Local"));
        QCOMPARE(a.groups->displayName(group), QString("Renamed"));
        Protocol::GroupInfo cached;
        QVERIFY(b.store.groupRepo.groupInfo(group, cached));
        QCOMPARE(cached.name, QString("Renamed"));
        QTRY_COMPARE(b.groups->nickname(group), QString("Beta"));
        QVERIFY(a.errors.isEmpty() && b.errors.isEmpty());
    }

    void removeAndRejoin()
    {
        User a, b;
        prepare("remove", {&a, &b});
        if (QTest::currentTestFailed()) return;
        qint64 group = 0;
        createPair(a, b, group);
        QVERIFY(a.messages->send(MessageService::ContactType::Group, group, "before", 0));
        QTRY_COMPARE(b.store.messageRepo.messages(1, group).size(), 1);
        a.groups->removeMember(group, b.id());
        QTRY_VERIFY(b.groups->order().isEmpty());
        QTRY_COMPARE(a.groups->info(group).member_count, 1);
        QCOMPARE(members(group), 1);
        QCOMPARE(b.groups->info(group).group_id, 0);
        b.operation(Type::Group_chat, Protocol::GroupChatRequest{group, "removed"}.toJson(), false);
        QVERIFY(a.messages->send(MessageService::ContactType::Group, group, "during", 0));
        QTRY_VERIFY(a.store.messageRepo.pendingOutgoing().isEmpty());
        a.groups->invite(group, {b.id()}, a.info.nickname);
        QTRY_VERIFY(b.groups->order().contains(group));
        b.offline();
        reconnect(b);
        QVERIFY(a.messages->send(MessageService::ContactType::Group, group, "after", 0));
        QTRY_COMPARE(b.store.messageRepo.messages(1, group).size(), 2);
        const auto history = b.store.messageRepo.messages(1, group);
        QCOMPARE(history.first().body, QString("before"));
        QCOMPARE(history.last().body, QString("after"));
    }

    void removalClosesDetails()
    {
        User owner;
        Peer member;
        prepare("panel", {&owner});
        signIn(member, "panel02");
        if (QTest::currentTestFailed()) return;
        MainWindow window(member.info, &member.client);
        window.show();
        auto *details = window.findChild<DetailPageController *>();
        QVERIFY(details);
        addFriend(owner, member);
        owner.groups->create("Panel", "01.png");
        QTRY_COMPARE(owner.groups->order().size(), 1);
        const auto id = owner.groups->order().first();
        member.inbox.clear();
        owner.groups->invite(id, {member.info.uid}, owner.info.nickname);
        QTRY_COMPARE(members(id), 2);
        QTRY_VERIFY(!member.last(Type::Group_list_result).isEmpty());
        details->openGroup(id, "Panel");
        auto *panel = window.findChild<QWidget *>("detailWindow");
        QVERIFY(panel && panel->isVisible());
        member.inbox.clear();
        owner.groups->removeMember(id, member.info.uid);
        QTRY_COMPARE(members(id), 1);
        QTRY_VERIFY(!member.last(Type::Group_list_result).isEmpty());
        QTRY_VERIFY(!panel->isVisible());
    }

    void dissolveWithOfflineMember()
    {
        User a, b, c;
        prepare("dissolve", {&a, &b, &c});
        if (QTest::currentTestFailed()) return;
        qint64 group = 0;
        createPair(a, b, group);
        addFriend(a, c);
        a.groups->invite(group, {c.id()}, a.info.nickname);
        QTRY_COMPARE(c.groups->info(group).member_count, 3);
        QVERIFY(a.messages->send(MessageService::ContactType::Group, group, "history", 0));
        QTRY_COMPARE(c.store.messageRepo.messages(1, group).size(), 1);
        QTRY_COMPARE(b.store.messageRepo.messages(1, group).size(), 1);
        c.offline();
        a.groups->dissolve(group);
        QTRY_VERIFY(!b.last(Type::Group_dissolve_result).isEmpty());
        QTRY_VERIFY(!a.last(Type::Group_dissolve_result).isEmpty());
        QVERIFY(a.groups->order().isEmpty() && b.groups->order().isEmpty());
        for (const QString &table : {"groups", "group_members", "group_messages", "group_requests",
                                     "group_member_nicknames", "group_delivery_acks"})
            QCOMPARE(scalar("SELECT count(*) FROM " + table + " WHERE group_id=?", {group}), 0);
        reconnect(c);
        QVERIFY(c.groups->order().isEmpty());
        QCOMPARE(c.groups->info(group).group_id, 0);
        QCOMPARE(c.store.messageRepo.messages(1, group).size(), 1);
        QCOMPARE(b.store.messageRepo.messages(1, group).size(), 1);
        c.operation(Type::Group_chat, Protocol::GroupChatRequest{group, "after"}.toJson(), false);
    }
};

QTEST_MAIN(SocialConsistencyTest)
#include "socialconsistencytest.moc"
