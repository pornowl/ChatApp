#include "ui/windows/conversationcontroller.h"
#include "ui/windows/mainwindow.h"
#include "ui/chat/conversationlist.h"
#include "ui/chat/contactspanel.h"
#include "ui/chat/messagetimeline.h"
#include "ui/chat/searchpopup.h"
#include "ui/common/theme.h"

#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QStackedWidget>
#include <QtTest>

class ConversationControllerTest : public QObject
{
    Q_OBJECT
    QTemporaryDir data{"conversations-XXXXXX"};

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

private slots:
    void initTestCase()
    {
        QVERIFY(data.isValid());
        QVERIFY(qputenv("MYCHAT_DATA_DIR", QDir::current().relativeFilePath(data.path()).toUtf8()));
        QCoreApplication::setOrganizationName("ConversationTest");
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, data.path());
        AppTheme::instance().initialize(qApp);
    }

    void restoreAndPreserveRemark()
    {
        {
            LocalStore store;
            QVERIFY(store.open(201));
            Protocol::FriendInfo info;
            info.id = 7;
            info.nickname = "Alice";
            info.account = "alice";
            info.remark = "Ally";
            QVERIFY(store.friendRepo.upsertUserProfiles({info}));
            QVERIFY(store.messageRepo.saveMessage(0, 7, false, "hi", 1000, 1, "Alice", 0, 0, 7));
        }
        ChatClient client;
        MainWindow window({201, "tester", "Me", {}, {}}, &client);
        window.show();
        auto *list = window.findChild<QListWidget *>("listChats");
        auto *controller = window.findChild<ConversationController *>();
        auto *title = window.findChild<QLabel *>("labelChatTitle");
        QVERIFY(list && controller && title);
        QCOMPARE(list->count(), 1);
        auto *name = rowLabel(list, "labelName");
        auto *preview = rowLabel(list, "labelLastMsg");
        QVERIFY(name && preview);
        QCOMPARE(name->text(), QString("Ally"));
        QCOMPARE(preview->text(), QString("hi"));
        controller->open(MainWindow::ContactType::Friend, 7, "Alice");
        receive(client, 201, 2, "new");
        QCOMPARE(name->text(), QString("Ally"));
        QVERIFY(title->text().startsWith("Ally"));
        QCOMPARE(preview->text(), QString("new"));
        QCOMPARE(list->count(), 1);
    }

    void unreadAndNavigation()
    {
        ChatClient client;
        MainWindow window({202, "tester", "Me", {}, {}}, &client);
        window.show();
        auto *list = window.findChild<QListWidget *>("listChats");
        auto *contacts = window.findChild<QPushButton *>("btnContacts");
        auto *chat = window.findChild<QPushButton *>("btnChat");
        auto *panel = window.findChild<ContactsPanel *>();
        auto *controller = window.findChild<ConversationController *>();
        auto *timeline = window.findChild<MessageTimeline *>();
        QVERIFY(list && contacts && chat && panel && controller && timeline);
        contacts->click();
        receive(client, 202, 11, "first");
        receive(client, 202, 12, "second");
        QCOMPARE(list->count(), 1);
        auto *badge = rowLabel(list, "labelBadge");
        QVERIFY(badge);
        QCOMPARE(badge->text(), QString("2"));
        panel->friendActivated(7);
        QCOMPARE(controller->currentKey(), QString("F:7"));
        QVERIFY(chat->isChecked());
        QVERIFY(badge->isHidden());
        QCOMPARE(timeline->bubbles().size(), 2);
        contacts->click();
        receive(client, 202, 13, "third");
        QCOMPARE(badge->text(), QString("1"));
        chat->click();
        QVERIFY(badge->isHidden());
        QCOMPARE(timeline->bubbles().size(), 3);
    }

    void separateGroupAndFriendOnRemoval()
    {
        ChatClient client;
        MainWindow window({203, "tester", "Me", {}, {}}, &client);
        window.show();
        auto *list = window.findChild<ConversationList *>();
        auto *controller = window.findChild<ConversationController *>();
        auto *search = window.findChild<SearchPopup *>();
        auto *stack = window.findChild<QStackedWidget *>("stackChat");
        auto *timeline = window.findChild<MessageTimeline *>();
        QVERIFY(list && controller && search && stack && timeline);
        QSignalSpy removed(controller, &ConversationController::activeRemoved);
        list->opened(1, 7, "Team");
        receive(client, 203, 21, "hello");
        QVERIFY(list->contains("F:7") && list->contains("G:7"));
        QVERIFY(timeline->bubbles().isEmpty());
        search->selected(0, 7, "Alice", 0);
        QCOMPARE(controller->currentKey(), QString("F:7"));
        QCOMPARE(timeline->bubbles().size(), 1);
        list->removalRequested("G:7", 1, 7);
        QCOMPARE(removed.size(), 0);
        Protocol::GroupChatPush ack;
        ack.group_id = 7;
        ack.from_id = 203;
        ack.msg_id = 22;
        ack.ts = 1022;
        ack.text = "sent";
        ack.request_id = "delayed";
        client.messageReceived({Protocol::MessageType::Group_chat, {}, ack.toJson()});
        QVERIFY(!list->contains("G:7") && list->contains("F:7"));
        QCOMPARE(controller->currentKey(), QString("F:7"));
        list->removalRequested("F:7", 0, 7);
        QCOMPARE(removed.size(), 1);
        QVERIFY(controller->currentKey().isEmpty());
        QVERIFY(timeline->bubbles().isEmpty());
        QCOMPARE(stack->currentWidget()->objectName(), QString("chatHolderPage"));
    }
};

QTEST_MAIN(ConversationControllerTest)
#include "conversationcontrollertest.moc"
