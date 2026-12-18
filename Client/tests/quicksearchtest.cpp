#include "chatscenariofixture.h"
#include "ui/dialogs/addfrienddialog.h"
#include "ui/dialogs/creategroupdialog.h"
#include "ui/dialogs/confirmdialog.h"
#include "ui/dialogs/invitefriendsdialog.h"
#include "ui/windows/mainwindow.h"
#include "ui/profile/baseprofile.h"
#include <QRadioButton>
#include <QToolButton>

namespace {
struct SearchForm {
    QRadioButton *friends;
    QRadioButton *group;
    QLineEdit *search;
    QPushButton *find;
    BaseProfile *profile;
    QLineEdit *message;
    QPushButton *send;
    QLabel *hint;

    explicit SearchForm(AddFriendDialog &dialog)
        : friends(dialog.findChild<QRadioButton *>("friendMode")),
          group(dialog.findChild<QRadioButton *>("groupMode")),
          search(dialog.findChild<QLineEdit *>("searchInput")),
          find(dialog.findChild<QPushButton *>("searchButton")),
          profile(dialog.findChild<BaseProfile *>()),
          message(dialog.findChild<QLineEdit *>("requestMessage")),
          send(dialog.findChild<QPushButton *>("sendRequest")),
          hint(dialog.findChild<QLabel *>("searchHint"))
    {}

    bool complete() const
    {
        return friends && group && search && find && profile && message && send && hint;
    }
};
}

class QuickSearchTest : public ChatScenarioFixture
{
    Q_OBJECT
private slots:
    void initTestCase() { setupScenario(); }
    void cleanupTestCase() { stopHost(); }

    void titleBarsAndMenu()
    {
        Peer a;
        a.client.connectToEndpoint("127.0.0.1", port);
        {
            LoginWindow login(&a.client);
            login.show();
            auto *min = login.findChild<QToolButton *>("btnTitleMin");
            QVERIFY(min && min->isVisible());
        }
        MainWindow window({101, "tester", "Tester", {}, {}}, &a.client);
        window.show();
        auto *min = window.findChild<QToolButton *>("btnTitleMin");
        QVERIFY(min && min->isVisible());
        auto *quick = window.findChild<QPushButton *>("btnQuickAdd");
        QVERIFY(quick);
        quick->click();
        auto *menu = window.findChild<QWidget *>("quickAddMenu");
        QVERIFY(menu && menu->isVisible());
        for (auto *button : menu->findChildren<QPushButton *>())
            if (button->text() == "添加好友|群聊") button->click();
        QPointer<AddFriendDialog> dialog = window.findChild<AddFriendDialog *>();
        QVERIFY(dialog && dialog->isVisible());
        QCOMPARE(dialog->windowTitle(), "添加好友|群聊");
        CreateGroupDialog create;
        InviteFriendsDialog invite({}, {});
        ConfirmDialog confirm("Confirm", "Question", "OK");
        for (auto *d : QList<QDialog *>{dialog.data(), &create, &invite, &confirm}) {
            QVERIFY(!d->findChild<QToolButton *>("btnTitleMin"));
            QVERIFY(d->findChild<QToolButton *>("btnTitleClose"));
        }
        dialog->findChild<QToolButton *>("btnTitleClose")->click();
        QTRY_VERIFY(!dialog);
        QVERIFY(!window.isMinimized());
    }

    void modesAndFriendRequest()
    {
        Peer a, b;
        signIn(a, "lookup01");
        signIn(b, "lookup02");
        if (QTest::currentTestFailed()) return;
        AddFriendDialog dialog(&a.client);
        dialog.show();
        SearchForm form(dialog);
        QVERIFY(form.complete());
        QVERIFY(form.friends->isChecked());
        form.search->setText(b.info.account);
        form.find->click();
        form.group->click();
        QVERIFY(form.search->text().isEmpty());
        QTRY_VERIFY(!a.last(Type::Friend_search_result).isEmpty());
        QVERIFY(!form.send->isEnabled() && !form.profile->isVisible());
        for (const auto &invalid : {"abc", "-1", "0", "1.5", "9999999999999999999999"}) {
            form.search->setText(invalid);
            form.find->click();
            QVERIFY(form.hint->text().contains("有效"));
        }
        form.search->setText("99999999");
        form.find->click();
        QTRY_VERIFY(form.hint->text().contains("未找到群聊"));
        form.friends->click();
        form.search->setText(b.info.account);
        QTest::keyClick(form.search, Qt::Key_Return);
        QTRY_VERIFY(form.send->isEnabled());
        QCOMPARE(form.profile->nickname(), b.info.nickname);
        form.message->setText("friend only");
        form.send->click();
        QTRY_COMPARE(b.last(Type::Friend_request_push)[Field::FROM_ID].toInteger(), a.info.uid);
        QTRY_COMPARE(form.send->text(), "已发送好友申请");
        form.group->click();
        QVERIFY(!form.send->isEnabled() && form.message->text().isEmpty());
        QVERIFY(!form.profile->isVisible());
    }

    void groupRequestAndApproval()
    {
        Peer owner, applicant;
        signIn(owner, "lookup11");
        signIn(applicant, "lookup12");
        if (QTest::currentTestFailed()) return;
        owner.send(Type::Group_create, Protocol::GroupCreateRequest{"Our group", "01.png"}.toJson());
        QTRY_VERIFY(!owner.last(Type::Group_create_result).isEmpty());
        const auto id = owner.last(Type::Group_create_result)[Field::GROUP_ID].toInteger();
        QVERIFY(id > 0);
        AddFriendDialog dialog(&applicant.client);
        dialog.show();
        SearchForm form(dialog);
        QVERIFY(form.complete());
        form.group->click();
        form.search->setText(QString::number(id));
        QTest::keyClick(form.search, Qt::Key_Return);
        QTRY_VERIFY(form.send->isEnabled());
        QCOMPARE(form.profile->nickname(), "Our group");
        QVERIFY(form.profile->account().contains(QString::number(id)));
        QVERIFY(form.profile->account().contains("1 人"));
        form.search->setText("1");
        QVERIFY(!form.send->isEnabled() && !form.profile->isVisible());
        form.search->setText(QString::number(id));
        form.find->click();
        QTRY_VERIFY(form.send->isEnabled());
        AppTheme::instance().toggle();
        QVERIFY(form.group->isChecked() && form.send->isEnabled());
        QCOMPARE(form.profile->nickname(), "Our group");
        AppTheme::instance().toggle();
        form.message->setText("申请说明");
        form.send->click();
        QVERIFY(!form.send->isEnabled());
        QTRY_COMPARE(owner.last(Type::Group_request_push)[Field::FROM_ID].toInteger(), applicant.info.uid);
        QCOMPARE(owner.last(Type::Group_request_push)[Field::MESSAGE].toString(), "申请说明");
        QTRY_COMPARE(form.send->text(), "已发送入群申请");
        form.find->click();
        QTRY_VERIFY(form.profile->isVisible());
        QVERIFY(!form.send->isEnabled());
        QCOMPARE(form.send->text(), "已发送入群申请");
        applicant.inbox.clear();
        applicant.send(Type::Group_join, Protocol::GroupJoinRequest{id, "again"}.toJson());
        QTRY_VERIFY(!applicant.last(Type::Operation_result).isEmpty());
        QVERIFY(!applicant.last(Type::Operation_result)[Field::RES].toBool());
        owner.send(Type::Group_request_reply, Protocol::GroupRequestReply{id, applicant.info.uid, false}.toJson());
        QTRY_VERIFY(form.send->isEnabled());
        owner.inbox.clear();
        form.send->click();
        QTRY_VERIFY(!owner.last(Type::Group_request_push).isEmpty());
        owner.send(Type::Group_request_reply, Protocol::GroupRequestReply{id, applicant.info.uid, true}.toJson());
        QTRY_COMPARE(form.send->text(), "已加入该群聊");
        QVERIFY(!form.send->isEnabled());
        QVERIFY(form.profile->account().contains("2 人"));
        applicant.send(Type::Group_chat, Protocol::GroupChatRequest{id, "hello"}.toJson());
        QTRY_COMPARE(owner.last(Type::Group_chat)[Field::TEXT].toString(), "hello");
    }

    void offlineOwner()
    {
        Peer owner, member;
        signIn(owner, "lookup21");
        signIn(member, "lookup22");
        if (QTest::currentTestFailed()) return;
        owner.send(Type::Group_create, Protocol::GroupCreateRequest{"Offline", "02.png"}.toJson());
        QTRY_VERIFY(!owner.last(Type::Group_create_result).isEmpty());
        const auto id = owner.last(Type::Group_create_result)[Field::GROUP_ID].toInteger();
        QVERIFY(id > 0);
        owner.client.closeConnection();
        QTRY_COMPARE(owner.client.state(), QAbstractSocket::UnconnectedState);
        owner.client.clearSession();

        AddFriendDialog dialog(&member.client);
        dialog.show();
        SearchForm form(dialog);
        QVERIFY(form.complete());
        form.group->click();
        form.search->setText(QString::number(id));
        form.find->click();
        QTRY_VERIFY(form.send->isEnabled());
        form.send->click();
        QTRY_COMPARE(form.send->text(), "已发送入群申请");
        signIn(owner, "lookup21", false);
        if (QTest::currentTestFailed()) return;
        owner.inbox.clear();
        owner.send(Type::Group_request_list, {});
        QTRY_VERIFY(!owner.last(Type::Group_request_list_result).isEmpty());
        const auto list = Protocol::GroupRequestList::fromJson(owner.last(Type::Group_request_list_result));
        QVERIFY(list);
        QCOMPARE(list->requests.size(), 1);
        QCOMPARE(list->requests.first().from_id, member.info.uid);
        QCOMPARE(list->requests.first().group_id, id);
        owner.send(Type::Group_request_reply, Protocol::GroupRequestReply{id, member.info.uid, true}.toJson());
        QTRY_COMPARE(form.send->text(), "已加入该群聊");
    }
};

QTEST_MAIN(QuickSearchTest)
#include "quicksearchtest.moc"
