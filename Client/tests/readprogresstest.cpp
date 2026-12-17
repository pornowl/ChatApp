#include "ui/windows/conversationcontroller.h"
#include "ui/windows/mainwindow.h"
#include "ui/chat/messagetimeline.h"
#include "ui/common/theme.h"

#include <QLabel>
#include <QListWidget>
#include <QSqlQuery>
#include <QScrollArea>
#include <QScrollBar>
#include <QtTest>

class ReadProgressTest : public QObject
{
    Q_OBJECT
    QTemporaryDir data{"read-progress-XXXXXX"};

    static void receive(ChatClient &client, qint64 uid, qint64 id, const QString &body)
    {
        Protocol::SingleChatPush push;
        push.from_id = 7;
        push.to_id = uid;
        push.msg_id = id;
        push.text = body;
        push.ts = 1000 + id;
        client.messageReceived({Protocol::MessageType::Single_chat, {}, push.toJson()});
    }

    static QLabel *rowLabel(QListWidget *list, const QString &name)
    {
        auto *row = list->itemWidget(list->item(0));
        return row ? row->findChild<QLabel *>(name) : nullptr;
    }

    static bool execute(const QString &sql)
    {
        const auto names = QSqlDatabase::connectionNames().filter("localstore_");
        if (names.size() != 1)
            return false;
        QSqlQuery query(QSqlDatabase::database(names.first()));
        return query.exec(sql);
    }

    using Peer = MessageService::ContactType;

private slots:
    void initTestCase()
    {
        QVERIFY(data.isValid());
        QVERIFY(qputenv("MYCHAT_DATA_DIR", QDir::current().relativeFilePath(data.path()).toUtf8()));
        QCoreApplication::setOrganizationName("ReadProgressTest");
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, data.path());
        AppTheme::instance().initialize(qApp);
    }

    void migrateAndReopen()
    {
        LocalStore store;
        QVERIFY(store.open(31));
        auto &repo = store.messageRepo;
        QVERIFY(repo.saveMessage(0, 7, false, "read", 1, 11, {}, 0, 3));
        QVERIFY(repo.saveMessage(0, 7, false, "new", 2, 12, {}, 0, 2));
        QVERIFY(repo.saveMessage(0, 7, false, "legacy", 3, 13));
        QVERIFY(repo.saveMessage(0, 7, true, "self", 4, 14, {}, 0, 2));
        QVERIFY(store.conversationRepo.upsertConversation(0, 7, "Alice"));
        QVERIFY(execute("DROP TRIGGER local_incoming_insert"));
        QVERIFY(execute("DROP TRIGGER local_incoming_state"));
        QVERIFY(execute("DROP TRIGGER local_unread_delete"));
        QVERIFY(execute("ALTER TABLE conversations DROP COLUMN unread_count"));
        QVERIFY(execute("ALTER TABLE conversations DROP COLUMN last_read_local_id"));
        for (int i = 0; i < 2; ++i)
        {
            QVERIFY(store.open(31));
            const auto rows = store.conversationRepo.conversations();
            QCOMPARE(rows.size(), 1);
            QCOMPARE(rows.first().peer_name, QString("Alice"));
            QCOMPARE(rows.first().unread_count, 1);
            QCOMPARE(rows.first().last_read_local_id, 1);
        }
    }

    void duplicatesLateDeliveryAndIsolation()
    {
        LocalStore store;
        QVERIFY(store.open(32));
        auto &repo = store.messageRepo;
        for (int i = 0; i < 2; ++i)
            QVERIFY(repo.saveMessage(0, 7, false, "first", 100, 50, {}, 0, 2));
        QCOMPARE(repo.unreadCount(0, 7).value_or(-1), 1);
        QVERIFY(repo.saveMessage(1, 7, false, "group", 100, 50, {}, 0, 2));
        MessageService service(32, store);
        QSignalSpy network(&service, &MessageService::sendRequested);
        QVERIFY(service.readConversation(Peer::Friend, 7));
        QVERIFY(service.readConversation(Peer::Friend, 7));
        QCOMPARE(network.size(), 1);
        QCOMPARE(repo.unreadCount(1, 7).value_or(-1), 1);
        QVERIFY(service.readConversation(Peer::Group, 7));
        QCOMPARE(network.size(), 1);
        QVERIFY(repo.saveMessage(0, 7, false, "late", 10, 12, {}, 0, 2));
        QCOMPARE(repo.unreadCount(0, 7).value_or(-1), 1);
        QVERIFY(service.readConversation(Peer::Friend, 7));
        const auto late = store.messages(0, 7).first();
        QCOMPARE(late.body, QString("late"));
        for (const auto &row : store.conversationRepo.conversations())
            if (row.peer_type == 0)
            {
                QCOMPARE(row.last_read_local_id, late.local_id);
                QCOMPARE(row.last_text, QString("first"));
            }
        QVERIFY(store.conversationRepo.deleteConversation(0, 7));
        QCOMPARE(store.conversationRepo.conversations().size(), 1);
        QCOMPARE(repo.unreadCount(0, 7).value_or(-1), 0);
    }

    void rollbackAndReceiptRecovery()
    {
        LocalStore store;
        QVERIFY(store.open(33));
        auto &repo = store.messageRepo;
        for (int i = 1; i <= 205; ++i)
            QVERIFY(repo.saveMessage(0, 7, false, "message", i, i, {}, 0, 2));
        QVERIFY(execute("CREATE TRIGGER fail_read BEFORE UPDATE OF state ON messages WHEN NEW.server_id=103 "
                        "BEGIN SELECT RAISE(ABORT,'read'); END"));
        MessageService service(33, store);
        QSignalSpy network(&service, &MessageService::sendRequested);
        QVERIFY(!service.readConversation(Peer::Friend, 7));
        QVERIFY(network.isEmpty());
        QCOMPARE(repo.unreadCount(0, 7).value_or(-1), 205);
        QCOMPARE(repo.unreadIds(0, 7).size(), 205);
        QVERIFY(repo.pendingReads().isEmpty());
        QVERIFY(execute("DROP TRIGGER fail_read"));
        service.pause();
        QVERIFY(service.readConversation(Peer::Friend, 7));
        QVERIFY(network.isEmpty());
        QVERIFY(store.open(33));
        QCOMPARE(repo.unreadCount(0, 7).value_or(-1), 0);
        QCOMPARE(repo.pendingReads().size(), 205);
        service.recover();
        QCOMPARE(network.size(), 205);
        for (int i = 1; i <= 205; ++i)
            service.handleMessage({Protocol::MessageType::Message_status, {},
                                   Protocol::MessageStatus{i, 3, 0, true}.toJson()});
        QVERIFY(store.open(33));
        QVERIFY(repo.pendingReads().isEmpty());
        QCOMPARE(store.conversationRepo.conversations().first().last_read_local_id, 205);
    }

    void scrollAndHistorySearch()
    {
        {
            LocalStore store;
            QVERIFY(store.open(35));
            for (int i = 1; i <= 205; ++i)
                QVERIFY(store.messageRepo.saveMessage(0, 7, false, "history", i, i, {}, 0, 2));
        }
        ChatClient client;
        MainWindow window({35, "tester", "Me", {}, {}}, &client);
        window.show();
        window.activateWindow();
        QTRY_VERIFY(window.isActiveWindow());
        auto *list = window.findChild<QListWidget *>("listChats");
        auto *controller = window.findChild<ConversationController *>();
        auto *area = window.findChild<QScrollArea *>("scrollMsgs");
        QVERIFY(list && controller && area);
        auto *badge = rowLabel(list, "labelBadge");
        QVERIFY(badge);
        QCOMPARE(badge->text(), QString("99+"));
        controller->open(Peer::Friend, 7, "Alice", 1);
        controller->resume();
        QCOMPARE(badge->text(), QString("99+"));
        controller->open(Peer::Friend, 7);
        QTRY_VERIFY(badge->isHidden());
        auto *bar = area->verticalScrollBar();
        QTRY_VERIFY(bar->maximum() > 10);
        bar->setValue(0);
        receive(client, 35, 206, "new");
        QCOMPARE(badge->text(), QString("1"));
        bar->setValue(bar->maximum());
        QTRY_VERIFY(badge->isHidden());
    }

    void singleReadDoesNotSkipEarlierUnread()
    {
        LocalStore store;
        QVERIFY(store.open(36));
        auto &repo = store.messageRepo;
        QVERIFY(repo.saveMessage(0, 7, false, "one", 1, 1, {}, 0, 2));
        QVERIFY(repo.saveMessage(0, 7, false, "two", 2, 2, {}, 0, 2));
        QVERIFY(repo.setState(0, 2, 3));
        QVERIFY(repo.setState(0, 2, 3));
        QVERIFY(store.open(36));
        QCOMPARE(repo.unreadCount(0, 7).value_or(-1), 1);
        QCOMPARE(repo.unreadIds(0, 7), QList<qint64>{1});
        QCOMPARE(store.conversationRepo.conversations().first().last_read_local_id, 2);
        const auto changed = repo.markConversationRead(0, 7);
        QVERIFY(changed);
        QCOMPARE(*changed, QList<qint64>{1});
        QCOMPARE(store.conversationRepo.conversations().first().last_read_local_id, 2);
    }

    void mutedBadgeAndBackground()
    {
        ChatClient client;
        MainWindow window({34, "tester", "Me", {}, {}}, &client);
        window.show();
        window.activateWindow();
        QTRY_VERIFY(window.isActiveWindow());
        auto *list = window.findChild<QListWidget *>("listChats");
        auto *controller = window.findChild<ConversationController *>();
        QVERIFY(list && controller);
        Protocol::FriendInfo info;
        info.id = 7;
        info.account = "alice";
        info.nickname = "Alice";
        info.muted = true;
        const auto sync = [&] {
            client.messageReceived({Protocol::MessageType::Friend_list, {},
                                    Protocol::FriendListResponse{{info}}.toJson()});
        };
        sync();
        receive(client, 34, 11, "hello");
        auto *badge = rowLabel(list, "labelBadge");
        QVERIFY(badge && badge->isHidden());
        info.muted = false;
        sync();
        QCOMPARE(badge->text(), QString("1"));
        controller->open(Peer::Friend, 7);
        QVERIFY(badge->isHidden());
        window.showMinimized();
        receive(client, 34, 12, "background");
        QCOMPARE(badge->text(), QString("1"));
        window.showNormal();
        window.activateWindow();
        QTRY_VERIFY(badge->isHidden());
    }
};

QTEST_MAIN(ReadProgressTest)
#include "readprogresstest.moc"
