#include "chatscenariofixture.h"
#include "presenters/grouppresenter.h"
#include "ui/dialogs/addfrienddialog.h"

#include <QLabel>
#include <QRadioButton>
#include <QSqlQuery>
#include <memory>

namespace {
struct User : Peer
{
    LocalStore store;
    std::unique_ptr<GroupPresenter> groups;
    qint64 id() const { return info.uid; }

    void bind()
    {
        QVERIFY(store.open(id()));
        groups = std::make_unique<GroupPresenter>(store, id(),
            [this](Type type, const QJsonObject &json) { return send(type, json); });
        QObject::connect(&client, &ChatClient::messageReceived, groups.get(), &GroupPresenter::handleMessage);
    }

    void logout()
    {
        client.closeConnection();
        QTRY_COMPARE(client.state(), QAbstractSocket::UnconnectedState);
        client.clearSession();
        inbox.clear();
    }
};
}

class PendingGroupRequestTest : public ChatScenarioFixture
{
    Q_OBJECT
    QSqlDatabase db;

    qint64 scalar(const QString &sql, qint64 group)
    {
        QSqlQuery q(db);
        if (!q.prepare(sql)) return -1;
        q.addBindValue(group);
        return q.exec() && q.next() ? q.value(0).toLongLong() : -1;
    }

    qint64 pending(qint64 group)
    {
        return scalar("SELECT count(*) FROM group_requests WHERE group_id=? AND status=0", group);
    }

    void create(User &owner, qint64 &id)
    {
        owner.inbox.clear();
        owner.groups->create("Pending", "01.png");
        QTRY_VERIFY(!owner.last(Type::Group_create_result).isEmpty());
        id = owner.last(Type::Group_create_result)[Field::GROUP_ID].toInteger();
        QVERIFY(id > 0);
    }

    void apply(AddFriendDialog &dialog, qint64 group)
    {
        dialog.show();
        auto *mode = dialog.findChild<QRadioButton *>("groupMode");
        auto *input = dialog.findChild<QLineEdit *>("searchInput");
        auto *find = dialog.findChild<QPushButton *>("searchButton");
        auto *message = dialog.findChild<QLineEdit *>("requestMessage");
        auto *send = dialog.findChild<QPushButton *>("sendRequest");
        QVERIFY(mode && input && find && message && send);
        mode->click();
        input->setText(QString::number(group));
        find->click();
        QTRY_VERIFY(send->isEnabled());
        message->setText("keep this message");
        send->click();
        QTRY_COMPARE(send->text(), "已发送入群申请");
        QVERIFY(!send->isEnabled());
        QCOMPARE(pending(group), 1);
    }

    void setupUsers(const QString &prefix, std::initializer_list<User *> users)
    {
        int i = 0;
        for (User *u : users) {
            signIn(*u, prefix + QString::number(++i));
            if (QTest::currentTestFailed()) return;
            u->bind();
        }
    }

private slots:
    void initTestCase()
    {
        setupScenario();
        db = QSqlDatabase::addDatabase("QSQLITE", "pending-check");
        db.setDatabaseName(dir.filePath("chatserver.db"));
        db.setConnectOptions("QSQLITE_OPEN_READONLY");
        QVERIFY(db.open());
    }

    void cleanupTestCase()
    {
        db.close();
        db = {};
        QSqlDatabase::removeDatabase("pending-check");
        stopHost();
    }

    void transfer_data()
    {
        QTest::addColumn<bool>("offline");
        QTest::addColumn<QString>("action");
        QTest::newRow("online-successor") << false << QString("accept");
        QTest::newRow("offline-successor") << true << QString("reject");
        QTest::newRow("transfer-then-dissolve") << false << QString("disband");
    }

    void transfer()
    {
        QFETCH(bool, offline);
        QFETCH(QString, action);
        User owner, successor, applicant;
        setupUsers(action, {&owner, &successor, &applicant});
        if (QTest::currentTestFailed()) return;
        addFriend(owner, successor);
        qint64 group = 0;
        create(owner, group);
        owner.groups->invite(group, {successor.id()}, owner.info.nickname);
        QTRY_VERIFY(successor.groups->order().contains(group));
        if (offline) successor.logout();
        AddFriendDialog dialog(&applicant.client);
        apply(dialog, group);
        if (QTest::currentTestFailed()) return;
        QTRY_COMPARE(owner.groups->requests().size(), 1);
        const auto original = owner.groups->requests().cbegin().value();
        owner.groups->transfer(group, successor.id());
        QTRY_VERIFY(owner.groups->requests().isEmpty());
        QCOMPARE(scalar("SELECT owner_id FROM groups WHERE group_id=?", group), successor.id());
        if (offline) {
            signIn(successor, successor.info.account, false);
            if (QTest::currentTestFailed()) return;
        }
        QTRY_COMPARE(successor.groups->requests().size(), 1);
        const auto moved = successor.groups->requests().cbegin().value();
        QCOMPARE(moved.group_id, group);
        QCOMPARE(moved.from_id, applicant.id());
        QCOMPARE(moved.message, "keep this message");
        QCOMPARE(moved.ts, original.ts);

        // 旧群主发出过期审批，再用同一连接刷新作为服务端处理完成的标志。
        owner.inbox.clear();
        owner.groups->reply(group, applicant.id(), true);
        owner.groups->refreshRequests();
        QTRY_VERIFY(!owner.last(Type::Group_request_list_result).isEmpty());
        QVERIFY(owner.groups->requests().isEmpty());
        QCOMPARE(pending(group), 1);
        QCOMPARE(scalar("SELECT count(*) FROM group_members WHERE group_id=?", group), 2);
        if (action == "disband") {
            owner.groups->dissolve(group);
            QTRY_VERIFY(!owner.last(Type::Group_dissolve_result).isEmpty());
            QVERIFY(!owner.last(Type::Group_dissolve_result)[Field::RES].toBool());
            QCOMPARE(pending(group), 1);
            successor.groups->dissolve(group);
            QTRY_VERIFY(successor.last(Type::Group_dissolve_result)[Field::RES].toBool());
            QVERIFY(successor.groups->requests().isEmpty());
            QCOMPARE(pending(group), 0);
            auto *hint = dialog.findChild<QLabel *>("searchHint");
            QVERIFY(hint);
            QTRY_VERIFY(hint->isVisible() && hint->text().contains("已失效"));
            return;
        }
        successor.groups->reply(group, applicant.id(), action == "accept");
        QTRY_COMPARE(pending(group), 0);
        auto *send = dialog.findChild<QPushButton *>("sendRequest");
        if (action == "reject") {
            QTRY_VERIFY(send->isEnabled());
            QCOMPARE(scalar("SELECT count(*) FROM group_members WHERE group_id=?", group), 2);
        } else {
            QTRY_COMPARE(send->text(), "已加入该群聊");
            QCOMPARE(scalar("SELECT count(*) FROM group_members WHERE group_id=?", group), 3);
        }
    }

    void dissolve()
    {
        User owner, applicant, other;
        setupUsers("dspend", {&owner, &applicant, &other});
        if (QTest::currentTestFailed()) return;
        qint64 group = 0, kept = 0;
        create(owner, group);
        create(owner, kept);
        AddFriendDialog dialog(&applicant.client);
        apply(dialog, group);
        if (QTest::currentTestFailed()) return;
        other.send(Type::Group_join, Protocol::GroupJoinRequest{group, "second"}.toJson());
        other.send(Type::Group_join, Protocol::GroupJoinRequest{kept, "other group"}.toJson());
        QTRY_COMPARE(owner.groups->requests().size(), 3);
        QCOMPARE(pending(group), 2);
        other.logout();
        owner.groups->dissolve(group);
        QTRY_VERIFY(owner.last(Type::Group_dissolve_result)[Field::RES].toBool());
        QTRY_COMPARE(owner.groups->requests().size(), 1);
        QCOMPARE(owner.groups->requests().cbegin().value().group_id, kept);
        QCOMPARE(pending(kept), 1);
        QCOMPARE(scalar("SELECT count(*) FROM group_requests WHERE group_id=?", group), 0);
        QCOMPARE(scalar("SELECT count(*) FROM groups WHERE group_id=?", group), 0);
        owner.inbox.clear();
        owner.groups->reply(group, applicant.id(), true);
        owner.groups->refreshRequests();
        QTRY_VERIFY(!owner.last(Type::Group_request_list_result).isEmpty());
        QCOMPARE(scalar("SELECT count(*) FROM group_members WHERE group_id=?", group), 0);
        signIn(other, other.info.account, false);
        if (QTest::currentTestFailed()) return;
        other.send(Type::Group_search, Protocol::GroupSearchRequest{group}.toJson());
        QTRY_VERIFY(!other.last(Type::Group_search_result).isEmpty());
        QVERIFY(!other.last(Type::Group_search_result)[Field::FOUND].toBool());
        auto *hint = dialog.findChild<QLabel *>("searchHint");
        auto *send = dialog.findChild<QPushButton *>("sendRequest");
        QVERIFY(hint && send);
        QTRY_VERIFY(hint->isVisible() && !send->isVisible());
        QVERIFY(hint->text().contains("解散") && hint->text().contains("已失效"));
        QVERIFY(!send->isEnabled());
        QCOMPARE(applicant.last(Type::Operation_result)[Field::GROUP_ID].toInteger(), group);
        QVERIFY(applicant.last(Type::Group_dissolve_result).isEmpty());
        dialog.findChild<QPushButton *>("searchButton")->click();
        QTRY_VERIFY(hint->text().contains("未找到"));
    }
};

QTEST_MAIN(PendingGroupRequestTest)
#include "pendinggrouprequesttest.moc"
