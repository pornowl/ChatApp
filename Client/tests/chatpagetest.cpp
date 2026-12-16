#include "ui/windows/mainwindow.h"
#include "ui/windows/chatpage.h"
#include "ui/chat/connectionstatusbar.h"
#include "ui/chat/conversationlist.h"
#include "ui/common/theme.h"
#include "ui/profile/frienddetail.h"
#include "ui/profile/groupdetail.h"

#include <QStackedWidget>
#include <QTextEdit>
#include <QToolButton>
#include <QtTest>

class ChatPageTest : public QObject
{
    Q_OBJECT
    QTemporaryDir data{"chatpage-XXXXXX"};

private slots:
    void initTestCase()
    {
        QVERIFY(data.isValid());
        QVERIFY(qputenv("MYCHAT_DATA_DIR", QDir::current().relativeFilePath(data.path()).toUtf8()));
        QCoreApplication::setOrganizationName("ChatWindowTest");
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, data.path());
        AppTheme::instance().initialize(qApp);
    }


    void typingAndPresence()
    {
        ChatClient client;
        MainWindow window({201, "tester", "Tester", {}, {}}, &client);
        window.show();
        auto *page = window.findChild<ChatPage *>();
        auto *title = window.findChild<QLabel *>("labelChatTitle");
        auto *list = window.findChild<ConversationList *>();
        auto *input = window.findChild<QTextEdit *>("editInput");
        QVERIFY(page && title && list && input);

        list->opened(0, 7, "Alice");
        QCOMPARE(title->text(), QStringLiteral("Alice（离线）"));
        page->setTyping(7, true);
        page->setOnline(true);
        page->setName("Alice2");
        QCOMPARE(title->text(), QStringLiteral("Alice2（正在输入...）"));
        page->setTyping(7, false);
        QCOMPARE(title->text(), QStringLiteral("Alice2（在线）"));

        input->setPlainText("draft");
        page->setTyping(7, true);
        list->opened(1, 8, "Team");
        QVERIFY(input->toPlainText().isEmpty());
        QCOMPARE(title->text(), QStringLiteral("Team"));
        page->setTyping(7, true, "Alice");
        page->setTyping(9, true, "Bob");
        page->setTyping(7, false);
        QCOMPARE(title->text(), QStringLiteral("Team（Bob 正在输入...）"));
        QTRY_COMPARE_WITH_TIMEOUT(title->text(), QStringLiteral("Team"), 4000);
    }

    void detailsAndConversationSwitch()
    {
        ChatClient client;
        MainWindow window({202, "tester", "Tester", {}, {}}, &client);
        window.show();
        auto *more = window.findChild<QToolButton *>("btnChatMore");
        auto *list = window.findChild<ConversationList *>();
        auto *popup = window.findChild<QWidget *>("detailWindow");
        auto *stack = window.findChild<QStackedWidget *>("detailStack");
        auto *input = window.findChild<QTextEdit *>("editInput");
        QVERIFY(more && list && popup && stack && input);

        list->opened(0, 7, "Alice");
        more->click();
        QVERIFY(popup->isVisible());
        QVERIFY(qobject_cast<FriendDetailWidget *>(stack->currentWidget()));
        QTest::keyClick(popup, Qt::Key_Escape);
        QVERIFY(popup->isHidden());

        more->click();
        list->opened(1, 8, "Team");
        QVERIFY(popup->isHidden());
        more->click();
        QVERIFY(qobject_cast<GroupDetailWidget *>(stack->currentWidget()));
        QVERIFY(popup->isVisible());
        auto *anchor = window.findChild<QWidget *>("scrollMsgs");
        QVERIFY(anchor);
        window.resize(window.width() + 80, window.height() + 40);
        QTRY_COMPARE(popup->mapToGlobal(QPoint(popup->width(), 0)),
                     anchor->mapToGlobal(QPoint(anchor->width(), 0)));
        QTest::mouseClick(input->viewport(), Qt::LeftButton);
        QVERIFY(popup->isHidden());

        more->click();
        list->removalRequested(ChatPresenter::conversationKey(MainWindow::ContactType::Group, 8), 1, 8);
        QVERIFY(popup->isHidden());
        QVERIFY(more->isHidden());
    }

    void connectionTransitions()
    {
        ChatClient client;
        MainWindow window({203, "tester", "Tester", {}, {}}, &client);
        window.show();
        auto *banner = window.findChild<ConnectionStatusBar *>();
        QVERIFY(banner && banner->isHidden());
        client.connectionLost();
        QVERIFY(banner->isVisible());
        window.resize(window.width() + 50, window.height());
        QCOMPARE(banner->width(), window.width());
        client.sessionRestored();
        QCOMPARE(banner->text(), QStringLiteral("已恢复连接"));
        client.sessionExpired("expired");
        QTest::qWait(2300);
        QVERIFY(banner->isVisible());
        QCOMPARE(banner->text(), QStringLiteral("expired"));
        client.sessionRestored();
        QTRY_VERIFY_WITH_TIMEOUT(banner->isHidden(), 3500);
    }
};

QTEST_MAIN(ChatPageTest)
#include "chatpagetest.moc"
