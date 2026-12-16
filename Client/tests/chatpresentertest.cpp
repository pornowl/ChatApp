#include "chatpresenter.h"
#include <QtTest>
#include <algorithm>

using Peer = ChatView::ContactType;
using Type = Protocol::MessageType;
using State = Protocol::MessageState;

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

class ChatPresenterTest : public QObject
{
    Q_OBJECT
    QTemporaryDir data{"chat-presenter-XXXXXX"};
    LocalStore store;

    static void receive(MessageService &service, qint64 peer, qint64 id)
    {
        Protocol::SingleChatPush push;
        push.from_id = peer;
        push.to_id = 1;
        push.msg_id = id;
        push.text = "hello";
        service.handleMessage({Type::Single_chat, {}, push.toJson()});
    }

    static void checkReceipt(const QList<QVariant> &args, qint64 id, State expected)
    {
        QCOMPARE(args.value(0).value<Type>(), Type::Message_status);
        auto status = Protocol::MessageStatus::fromJson(args.value(1).toJsonObject());
        QVERIFY(status.has_value());
        QCOMPARE(status->msg_id, id);
        QCOMPARE(status->state, int(expected));
    }

private slots:
    void initTestCase()
    {
        QVERIFY(data.isValid());
        QVERIFY(qputenv("MYCHAT_DATA_DIR", QDir::current().relativeFilePath(data.path()).toUtf8()));
        QVERIFY(store.open(1));
    }

    void hiddenChatDefersRead()
    {
        TestView view;
        MessageService service(1, store);
        ChatPresenter chat(view, service, store, 1);
        QSignalSpy network(&service, &MessageService::sendRequested);
        chat.open(Peer::Friend, 2, "Alice");
        receive(service, 2, 10);
        checkReceipt(network.value(0), 10, State::Read);
        view.visible = false;
        receive(service, 2, 11);
        QCOMPARE(view.incoming, 2);
        QCOMPARE(view.badges.value("F:2"), 1);
        checkReceipt(network.value(1), 11, State::Delivered);
        chat.resume();
        QCOMPARE(network.size(), 2);
        view.visible = true;
        chat.resume();
        chat.resume();
        QCOMPARE(view.badges.value("F:2"), 0);
        QCOMPARE(network.size(), 3);
        checkReceipt(network.value(2), 11, State::Read);
    }

    void separateGroupAndFriend()
    {
        TestView view;
        MessageService service(1, store);
        ChatPresenter chat(view, service, store, 1);
        QSignalSpy network(&service, &MessageService::sendRequested);
        chat.open(Peer::Group, 3, "team");
        receive(service, 3, 20);
        receive(service, 3, 21);
        QCOMPARE(view.incoming, 0);
        QCOMPARE(view.badges.value("F:3"), 2);
        QCOMPARE(view.badges.value("G:3"), 0);
        chat.open(Peer::Friend, 3, "Bob");
        QCOMPARE(view.history.size(), 2);
        QCOMPARE(view.badges.value("F:3"), 0);
        QCOMPARE(network.size(), 4);
        view.muted.insert(3);
        chat.open(Peer::Group, 3, "team");
        receive(service, 3, 22);
        QCOMPARE(view.badges.value("F:3"), 0);
        checkReceipt(network.value(4), 22, State::Delivered);
        view.visible = false;
        Protocol::GroupChatPush group;
        group.group_id = 3;
        group.from_id = 4;
        group.msg_id = 22;
        group.text = "team";
        service.handleMessage({Type::Group_chat, {}, group.toJson()});
        QCOMPARE(view.badges.value("G:3"), 1);
        QCOMPARE(network.size(), 5);
    }

    void removeAndSend()
    {
        TestView view;
        MessageService service(1, store);
        ChatPresenter chat(view, service, store, 1);
        QSignalSpy network(&service, &MessageService::sendRequested);
        chat.open(Peer::Friend, 4, "C");
        chat.remove(Peer::Group, 4);
        QCOMPARE(chat.currentKey(), QString("F:4"));
        chat.send("hello", 0);
        QCOMPARE(view.outgoing, 1);
        QCOMPARE(network.size(), 1);
        service.reject(network[0][2].toString(), "blocked");
        QCOMPARE(view.failure, QString("blocked"));
        view.visible = false;
        receive(service, 4, 31);
        chat.remove(Peer::Friend, 4);
        QVERIFY(chat.currentKey().isEmpty());
        QVERIFY(store.messages(0, 4).isEmpty());
        chat.send("discard", 0);
        view.visible = true;
        chat.resume();
        QCOMPARE(network.size(), 2);
        receive(service, 4, 32);
        QCOMPARE(view.badges.value("F:4"), 1);
    }

    void searchBeyondLatestPage()
    {
        TestView view;
        MessageService service(1, store);
        ChatPresenter chat(view, service, store, 1);
        for (int i = 1; i <= 202; ++i)
            QVERIFY(store.saveMessage(1, 5, false, QString::number(i), i, 1000 + i, "Amy", 0));
        const auto rows = store.messages(1, 5, 202);
        QCOMPARE(rows.size(), 202);
        const qint64 focus = rows.first().local_id;
        chat.open(Peer::Group, 5, "team");
        QCOMPARE(view.history.size(), 200);
        QVERIFY(view.history.first().local_id != focus);
        chat.open(Peer::Group, 5, "team", focus);
        QVERIFY(std::any_of(view.history.cbegin(), view.history.cend(),
                           [focus](const LocalMessage &m) { return m.local_id == focus; }));
    }
};

QTEST_GUILESS_MAIN(ChatPresenterTest)
#include "chatpresentertest.moc"
