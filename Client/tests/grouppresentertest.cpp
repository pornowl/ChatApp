#include "presenterfixture.h"

class GroupPresenterTest : public QObject
{
    Q_OBJECT
private slots:
    void membershipAndHistory()
    {
        PresenterFixture f;
        QVERIFY(f.open());
        Protocol::GroupListResponse list{{{8, 1, "Team", "avatar", 2, 5}}};
        f.groups.handleMessage({Type::Group_list_result, {}, list.toJson()});
        f.groups.requestProfile(8);
        QCOMPARE(f.sent.size(), 1);
        QCOMPARE(f.sent.first().type, Type::Group_member_list);
        Protocol::GroupMemberInfo member{1, "account", "name", {}, {}, true, "alias", true, 1};
        Protocol::GroupMemberListResult result{true, {}, 8, "Team", "avatar", 1, 5, {member}};
        f.groups.handleMessage({Type::Group_member_list_result, "1", result.toJson()});
        QCOMPARE(f.groups.nickname(8), QString("alias"));
        QCOMPARE(f.store.groupProfileVersion(8), 5);
        f.groups.setRemark(8, " Project ");
        QCOMPARE(f.groups.displayName(8), QString("Project"));
        QCOMPARE(f.store.groupRemark(8), QString("Project"));
        QVERIFY(f.store.saveMessage(1, 8, false, "history", 1, 5, "name"));
        f.groups.handleMessage({Type::Group_leave_result, {}, Protocol::GroupLeaveResult{true, {}, 8}.toJson()});
        QVERIFY(f.groups.order().isEmpty());
        QCOMPARE(f.store.messages(1, 8).size(), 1);
    }

    void invitationReceipts()
    {
        PresenterFixture f;
        QSignalSpy status(&f.groups, &GroupPresenter::status);
        f.groups.invite(8, {2, 3}, "Alice");
        QCOMPARE(f.sent.size(), 2);
        Protocol::GroupInviteResult r{true, true, {}, 8, 2};
        f.groups.handleMessage({Type::Group_invite_result, "1", r.toJson()});
        f.groups.handleMessage({Type::Group_invite_result, "1", r.toJson()});
        QVERIFY(f.groups.inviting());
        QVERIFY(status.isEmpty());
        r = {false, false, "denied", 8, 3};
        f.groups.handleMessage({Type::Group_invite_result, "2", r.toJson()});
        QVERIFY(!f.groups.inviting());
        QCOMPARE(status.size(), 1);
        QVERIFY(status.first()[1].toString().contains("denied"));
        QVERIFY(status.first()[2].toBool());
    }

    void nicknameValidation()
    {
        PresenterFixture f;
        Protocol::GroupMemberInfo member;
        member.user_id = 2;
        member.group_nickname = "Alice";
        QSignalSpy errors(&f.groups, &GroupPresenter::nicknameError);
        f.groups.setNickname(8, " alice ", "Bob", {{2, member}});
        f.groups.setNickname(8, " ", "Bob", {});
        f.groups.setNickname(8, QString(21, 'a'), "Bob", {});
        QCOMPARE(errors.size(), 3);
        QVERIFY(f.sent.isEmpty());
        f.groups.setNickname(8, "New", "Bob", {});
        QCOMPARE(f.sent.size(), 1);
        QCOMPARE(f.sent.first().type, Type::Group_nickname_set);
    }
};

QTEST_GUILESS_MAIN(GroupPresenterTest)
#include "grouppresentertest.moc"
