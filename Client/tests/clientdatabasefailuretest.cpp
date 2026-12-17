#include "presenters/chatpresenter.h"
#include "presenters/grouppresenter.h"
#include "ui/chat/chatcomposer.h"

#include <QPushButton>
#include <QSqlQuery>
#include <QTextEdit>
#include <QtTest>

using Peer = ChatView::ContactType;
using Type = Protocol::MessageType;

class TestView : public ChatView
{
public:
    bool visible = true;
    QSet<qint64> muted;
    QHash<QString, int> badges;
    QList<LocalMessage> history;
    int incoming = 0;
    int outgoing = 0;
    int confirmed = 0;
    QString failure;
    int state = 0;

    bool isChatPageVisible() const override { return visible; }
    bool isFriendMuted(qint64 uid) const override { return muted.contains(uid); }
    void setUnread(const QString &key, int count) override { badges[key] = count; }
    void showConversation(Peer, qint64, const QString &, const QList<LocalMessage> &rows) override
    {
        history = rows;
        visible = true;
    }
    void showIncoming(Peer, qint64, const LocalMessage &, bool, bool active) override
    {
        if (active)
            ++incoming;
    }
    void showOutgoing(const LocalMessage &) override { ++outgoing; }
    void showSent(Peer, qint64, const LocalMessage &) override { ++confirmed; }
    void showFailure(const QString &, const QString &reason) override { failure = reason; }
    void showState(qint64, int value) override { state = value; }
};

class ClientDatabaseFailureTest : public QObject
{
    Q_OBJECT
    QTemporaryDir dir{"storage-failures-XXXXXX"};
    LocalStore store;
    QString connection;

    bool execute(const QString &sql)
    {
        QSqlQuery q(QSqlDatabase::database(connection));
        return q.exec(sql);
    }

private slots:
    void init()
    {
        QVERIFY(dir.isValid());
        QVERIFY(qputenv("MYCHAT_DATA_DIR", QDir::current().relativeFilePath(dir.path()).toUtf8()));
        static int account = 0;
        QVERIFY(store.open(++account));
        const auto names = QSqlDatabase::connectionNames().filter("localstore_");
        QCOMPARE(names.size(), 1);
        connection = names.first();
    }
    void cleanup() { store.close(); }

    void draftSurvivesFailure()
    {
        TestView view;
        MessageService service(1, store);
        ChatPresenter chat(view, service, store, 1);
        QVERIFY(chat.open(Peer::Friend, 2, "Bob"));
        QSignalSpy network(&service, &MessageService::sendRequested);
        QSignalSpy errors(&service, &MessageService::storageError);
        QTextEdit input;
        QPushButton send, emoji, image, file;
        ChatComposer composer(&input, &send, &emoji, &image, &file);
        composer.setTextSender([&](const QString &text) { return chat.send(text, 0); });
        input.setPlainText(" hello ");
        QVERIFY(execute("PRAGMA query_only=ON"));
        send.click();
        QCOMPARE(input.toPlainText(), QString(" hello "));
        QCOMPARE(view.outgoing, 0);
        QVERIFY(network.isEmpty());
        QCOMPARE(errors.size(), 1);
        QVERIFY(execute("PRAGMA query_only=OFF"));
        send.click();
        QVERIFY(input.toPlainText().isEmpty());
        QCOMPARE(network.size(), 1);
        QCOMPARE(view.outgoing, 1);
    }

    void retryOnlyTransientErrors()
    {
        MessageService service(1, store, 100);
        QSignalSpy network(&service, &MessageService::sendRequested);
        QSignalSpy failed(&service, &MessageService::failed);
        QVERIFY(service.send(Peer::Friend, 2, "hello", 0));
        QCOMPARE(network.size(), 1);
        const auto request = network.first()[2].toString();
        Protocol::OperationResult error{false, "storage unavailable", true};
        service.handleMessage({Type::Operation_result, request, error.toJson()});
        QVERIFY(failed.isEmpty());
        QTRY_VERIFY(network.size() >= 2);
        QCOMPARE(network.at(1)[2].toString(), request);
        error = {false, "denied", false};
        service.handleMessage({Type::Operation_result, request, error.toJson()});
        QCOMPARE(failed.size(), 1);
        QCOMPARE(failed.first()[1].toString(), QString("denied"));
        QVERIFY(store.messageRepo.pendingOutgoing().isEmpty());
    }

    void failedAckPersistence()
    {
        MessageService service(1, store);
        QSignalSpy network(&service, &MessageService::sendRequested);
        QSignalSpy sent(&service, &MessageService::sent);
        QSignalSpy errors(&service, &MessageService::storageError);
        QVERIFY(service.send(Peer::Group, 9, "team", 0));
        QCOMPARE(network.size(), 1);
        Protocol::GroupChatPush push;
        push.msg_id = 42;
        push.group_id = 9;
        push.from_id = 1;
        push.request_id = network.first()[2].toString();
        push.ack_required = true;
        push.text = "team";
        QVERIFY(execute("PRAGMA query_only=ON"));
        service.handleMessage({Type::Group_chat, {}, push.toJson()});
        QCOMPARE(errors.size(), 1);
        QVERIFY(sent.isEmpty());
        QCOMPARE(network.size(), 1);
        QCOMPARE(store.messageRepo.pendingOutgoing().size(), 1);
        QVERIFY(execute("PRAGMA query_only=OFF"));
        service.handleMessage({Type::Group_chat, {}, push.toJson()});
        QCOMPARE(sent.size(), 1);
        QCOMPARE(network.size(), 2);
        QVERIFY(store.messageRepo.pendingOutgoing().isEmpty());
    }

    void loopbackRollback()
    {
        MessageService service(1, store);
        QSignalSpy outgoing(&service, &MessageService::outgoingReady);
        QVERIFY(execute("CREATE TRIGGER fail_echo BEFORE INSERT ON messages WHEN NEW.is_self=0 "
                        "BEGIN SELECT RAISE(ABORT, 'echo'); END"));
        QVERIFY(!service.send(Peer::Friend, 1, "test", 0));
        QVERIFY(outgoing.isEmpty());
        QVERIFY(store.messages(0, 1).isEmpty());
        QVERIFY(store.conversationRepo.conversations().isEmpty());
    }

    void preserveUnreadAndHistory()
    {
        TestView view;
        MessageService service(1, store);
        ChatPresenter chat(view, service, store, 1);
        QSignalSpy network(&service, &MessageService::sendRequested);
        QSignalSpy errors(&chat, &ChatPresenter::storageError);
        QVERIFY(store.messageRepo.saveMessage(0, 2, false, "hello", 1, 42, {}, 0, 2));
        chat.restoreUnread();
        QVERIFY(execute("PRAGMA query_only=ON"));
        QVERIFY(chat.open(Peer::Friend, 2, "Bob"));
        QCOMPARE(view.badges.value("F:2"), 1);
        QVERIFY(network.isEmpty());
        QVERIFY(!chat.remove(Peer::Friend, 2));
        QCOMPARE(chat.peerId(), 2);
        QVERIFY(execute("PRAGMA query_only=OFF"));
        chat.resume();
        QCOMPARE(view.badges.value("F:2"), 0);
        QCOMPARE(network.size(), 1);
        QVERIFY(execute("ALTER TABLE messages RENAME TO unavailable"));
        QVERIFY(!chat.open(Peer::Group, 9, "Team"));
        QCOMPARE(chat.peerId(), 2);
        QCOMPARE(view.history.size(), 1);
        QCOMPARE(errors.size(), 2);
    }

    void snapshotFailureKeepsPreviousVersion()
    {
        Protocol::GroupInfo group{9, 1, "Team", "avatar", 1, 1};
        Protocol::GroupMemberInfo member{1, "account", "name", {}, {}, true, "old", true, 1};
        QVERIFY(store.groupRepo.saveSnapshot(group, {member}));
        QVERIFY(execute("CREATE TRIGGER fail_info BEFORE UPDATE ON group_info "
                        "BEGIN SELECT RAISE(ABORT, 'metadata'); END"));
        group.profile_version = 2;
        member.group_nickname = "new";
        QVERIFY(!store.groupRepo.saveSnapshot(group, {member}));
        QCOMPARE(store.groupRepo.groupProfileVersion(9), 1);
        Protocol::GroupMemberInfo cached;
        QVERIFY(store.groupRepo.groupMemberProfile(9, 1, cached));
        QCOMPARE(cached.group_nickname, QString("old"));
    }

    void remarkAndCache()
    {
        GroupPresenter groups(store, 1, [](Type, const QJsonObject &) { return QString(); });
        QSignalSpy errors(&groups, &GroupPresenter::storageError);
        QSignalSpy changed(&groups, &GroupPresenter::changed);
        QVERIFY(!groups.setRemark(9, "missing"));
        Protocol::GroupListResponse list{{{9, 1, "Team", "avatar", 2, 5}}};
        groups.handleMessage({Type::Group_list_result, {}, list.toJson()});
        QVERIFY(groups.setRemark(9, "old"));
        changed.clear();
        QVERIFY(execute("PRAGMA query_only=ON"));
        QVERIFY(!groups.setRemark(9, "new"));
        QVERIFY(changed.isEmpty());
        QCOMPARE(groups.displayName(9), QString("old"));
        list.groups.append({10, 1, "Other", "avatar", 2, 5});
        groups.handleMessage({Type::Group_list_result, {}, list.toJson()});
        QCOMPARE(errors.size(), 1);
        QCOMPARE(groups.displayName(10), QString("Other"));
        QCOMPARE(groups.displayName(9), QString("old"));
    }
};

QTEST_MAIN(ClientDatabaseFailureTest)
#include "clientdatabasefailuretest.moc"
