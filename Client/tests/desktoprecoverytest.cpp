#include "chatscenariofixture.h"
#include "ui/windows/mainwindow.h"
#include "ui/windows/conversationcontroller.h"

#include <QLabel>
#include <QSqlQuery>
#include <QTextEdit>
#include <QToolTip>

class DesktopRecoveryTest : public ChatScenarioFixture
{
    Q_OBJECT
private slots:
    void initTestCase() { setupScenario(); }
    void cleanupTestCase() { stopHost(); }

    void retryLogin()
    {
        Peer original;
        signIn(original, "retry01");
        if (QTest::currentTestFailed()) return;
        original.client.closeConnection();
        QTRY_COMPARE(original.client.state(), QAbstractSocket::UnconnectedState);

        Peer peer;
        peer.client.connectToEndpoint("127.0.0.1", port);
        LoginWindow login(&peer.client);
        login.show();
        QTRY_VERIFY(peer.client.isEncrypted());
        QSignalSpy success(&login, &LoginWindow::loginSucceeded);
        auto hasHint = [&](const QString &hint) {
            for (auto *label : login.findChildren<QLabel *>())
                if (label->isVisible() && label->text().contains(hint))
                    return true;
            return false;
        };
        auto fill = [&](const char *field, const QString &value) {
            auto *edit = login.findChild<QLineEdit *>(field);
            QVERIFY(edit);
            edit->setText(value);
        };
        auto click = [&](const char *name) {
            auto *button = login.findChild<QPushButton *>(name);
            QVERIFY(button);
            button->click();
        };
        click("registerPushButton");
        fill("newAccLineEdit", "retry01");
        fill("newNameLineEdit", "retry01");
        fill("newPasswdLineEdit", "TestOnly-1234");
        click("registerNewAccPushButton");
        QTRY_VERIFY(hasHint("账号已存在"));
        click("returnPushButton");
        fill("accountLineEdit", "retry01");
        fill("passwdLineEdit", "TypoOnly-1234");
        click("loginPushButton");
        QTRY_VERIFY(hasHint("账号或密码错误"));
        QVERIFY(login.isVisible());
        QCOMPARE(success.size(), 0);
        fill("passwdLineEdit", "TestOnly-1234");
        click("loginPushButton");
        QTRY_VERIFY(!login.isVisible() && peer.client.sessionReady());
        QCOMPARE(success.size(), 1);
    }

    void retryDraftAfterWriteFailure()
    {
        Peer a, b;
        signIn(a, "draft01");
        signIn(b, "draft02");
        if (QTest::currentTestFailed()) return;
        MainWindow window(a.info, &a.client);
        window.show();
        addFriend(a, b);
        auto *chat = window.findChild<ConversationController *>();
        auto *edit = window.findChild<QTextEdit *>("editInput");
        auto *send = window.findChild<QPushButton *>("btnSend");
        QVERIFY(chat && edit && send);
        chat->open(MainWindow::ContactType::Friend, b.info.uid, b.info.nickname);
        QVERIFY(send->isEnabled());
        LocalStore check;
        QVERIFY(check.open(a.info.uid));
        const auto conn = QStringLiteral("draft-failure");
        const auto cleanup = qScopeGuard([&] { QSqlDatabase::removeDatabase(conn); });
        auto db = QSqlDatabase::addDatabase("QSQLITE", conn);
        db.setDatabaseName(dir.filePath(QString("client/accounts/%1/account.db").arg(a.info.uid)));
        QVERIFY(db.open());
        QSqlQuery q(db);
        QVERIFY(q.exec("CREATE TRIGGER fail_draft BEFORE INSERT ON messages "
                       "BEGIN SELECT RAISE(FAIL,'write unavailable'); END"));
        edit->setPlainText("  \n  ");
        send->click();
        const auto draft = QString::fromUtf8("中文第一行\nsecond 🙂");
        edit->setPlainText(draft);
        send->click();
        QCOMPARE(edit->toPlainText(), draft);
        QTRY_VERIFY(QToolTip::text().contains("本地消息保存失败"));
        QVERIFY(check.messages(0, b.info.uid).isEmpty());
        QVERIFY(b.last(Type::Single_chat).isEmpty());
        QVERIFY(q.exec("DROP TRIGGER fail_draft"));
        send->click();
        QVERIFY(edit->toPlainText().isEmpty());
        QTRY_COMPARE(b.last(Type::Single_chat)["text"].toString(), draft);
        QTRY_VERIFY(check.messageRepo.pendingOutgoing().isEmpty());
        QCOMPARE(check.messages(0, b.info.uid).size(), 1);
        QCOMPARE(check.messages(0, b.info.uid).first().body, draft);
        int received = 0;
        for (const auto &frame : std::as_const(b.inbox))
            if (frame.type == Type::Single_chat) ++received;
        QCOMPARE(received, 1);
    }

    void switchAndReopen()
    {
        Peer a, b, c;
        signIn(a, "switch01");
        signIn(b, "switch02");
        signIn(c, "switch03");
        if (QTest::currentTestFailed()) return;
        LocalStore check;
        QVERIFY(check.open(a.info.uid));
        auto unread = [&](Peer &p) { return check.messageRepo.unreadCount(0, p.info.uid).value_or(-1); };
        {
            MainWindow window(a.info, &a.client);
            window.show();
            addFriend(a, b);
            addFriend(a, c);
            for (int round = 0; round < 5; ++round)
                for (auto *p : {&b, &c})
                    p->send(Type::Single_chat, Protocol::SingleChatRequest{a.info.uid, "same"}.toJson());
            QTRY_COMPARE(unread(b), 5);
            QTRY_COMPARE(unread(c), 5);
        }
        {
            MainWindow reopened(a.info, &a.client);
            reopened.show();
            auto *chat = reopened.findChild<ConversationController *>();
            QVERIFY(chat);
            QCOMPARE(unread(b), 5);
            QCOMPARE(unread(c), 5);
            chat->open(MainWindow::ContactType::Friend, b.info.uid, b.info.nickname);
            QTRY_COMPARE(unread(b), 0);
            QCOMPARE(unread(c), 5);
            for (int i = 0; i < 10; ++i) {
                auto &p = i % 2 ? b : c;
                chat->open(MainWindow::ContactType::Friend, p.info.uid, p.info.nickname);
                QCOMPARE(chat->peerId(), p.info.uid);
            }
            QTRY_COMPARE(unread(c), 0);
        }
        check.close();
        QVERIFY(check.open(a.info.uid));
        for (auto *p : {&b, &c}) {
            QCOMPARE(unread(*p), 0);
            const auto rows = check.messages(0, p->info.uid);
            QCOMPARE(rows.size(), 5);
            for (const auto &row : rows) {
                QCOMPARE(row.body, "same");
                QCOMPARE(row.sender_id, p->info.uid);
            }
        }
    }
};

QTEST_MAIN(DesktopRecoveryTest)
#include "desktoprecoverytest.moc"
