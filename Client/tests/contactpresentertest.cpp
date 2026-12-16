#include "presenterfixture.h"

class ContactPresenterTest : public QObject
{
    Q_OBJECT
private slots:
    void listAndSettings()
    {
        PresenterFixture f;
        QVERIFY(f.open());
        Protocol::FriendInfo alice{2, "alice", "Alice"};
        Protocol::FriendInfo bob{3, "bob", "Bob"};
        QSignalSpy updates(&f.contacts, &ContactPresenter::listReady);
        f.contacts.handleMessage({Type::Friend_list, {}, Protocol::FriendListResponse{{alice}}.toJson()});
        QCOMPARE(updates.size(), 1);
        QVERIFY(updates.first()[1].value<QSet<qint64>>().isEmpty());
        f.contacts.handleMessage({Type::Friend_list, {}, Protocol::FriendListResponse{{alice, bob}}.toJson()});
        QCOMPARE(updates.last()[1].value<QSet<qint64>>(), QSet<qint64>{3});
        Protocol::FriendSettingsResult settings{true, {}, 2, "A", true, false};
        f.contacts.handleMessage({Type::Friend_settings_result, {}, settings.toJson()});
        Protocol::FriendInfo cached;
        QVERIFY(f.store.userProfile(2, cached));
        QVERIFY(cached.muted);
        QCOMPARE(cached.remark, QString("A"));
        auto panel = f.contacts.panel(f.groups);
        QCOMPARE(panel.friends.size(), 2);
        QCOMPARE(panel.friends.first().remark, QString("A"));
        f.contacts.handleMessage({Type::Friend_delete_result, {},
                                  Protocol::FriendDeleteResult{true, {}, 2}.toJson()});
        QCOMPARE(f.contacts.inviteCandidates().size(), 1);
        QVERIFY(f.store.userProfile(2, cached));
    }

    void offlineSettings()
    {
        PresenterFixture f;
        f.connected = false;
        QSignalSpy saved(&f.contacts, &ContactPresenter::settingsSaved);
        f.contacts.settings(7, "alias", true, false);
        QCOMPARE(saved.size(), 1);
        const auto result = saved.first().first().value<Protocol::FriendSettingsResult>();
        QVERIFY(!result.ok);
        QCOMPARE(result.uid, 7);
        QVERIFY(!result.err.isEmpty());
        QVERIFY(f.sent.isEmpty());
    }

    void requestsAndProfiles()
    {
        PresenterFixture f;
        QVERIFY(f.open());
        Protocol::FriendRequestList list{{{2, "a", "Alice", "hi", 1}, {3, "b", "Bob", "hey", 2}}};
        f.contacts.handleMessage({Type::Friend_request_list_result, {}, list.toJson()});
        auto rows = f.contacts.panel(f.groups).friendRequests;
        QCOMPARE(rows.size(), 2);
        QCOMPARE(rows.first().from_id, 3);
        f.connected = false;
        f.contacts.reply(3, true);
        QCOMPARE(f.contacts.panel(f.groups).friendRequests.size(), 2);
        f.connected = true;
        f.contacts.reply(3, true);
        QCOMPARE(f.contacts.panel(f.groups).friendRequests.size(), 1);
        f.contacts.requestProfile(2);
        f.contacts.requestProfile(2);
        QCOMPARE(f.sent.size(), 2);
        Protocol::FriendProfileResult result{true, {}, 2, {2, "alice", "Alice"}};
        f.contacts.handleMessage({Type::Friend_profile_result, "2", result.toJson()});
        QVERIFY(f.contacts.inviteCandidates().isEmpty());
        f.contacts.requestProfile(2);
        QCOMPARE(f.sent.size(), 3);
    }
};

QTEST_GUILESS_MAIN(ContactPresenterTest)
#include "contactpresentertest.moc"
